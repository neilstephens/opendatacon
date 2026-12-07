-- Kafka DOE (dynamic operating envelope) -> IEEE 1815.2 schedule.
-- One DOE message deserialises to the ordered writes that create and enable DNP3 schedules (1815.2 6.1.4):
--   select the schedule (AO3000), header (AO3001-AO3009), steps (4 AOs each from AO3010), submit (BO3000), enable (BO3001).
-- A schedule has 100 steps at most, so a long DOE becomes several schedules (AO3000 index ScheduleBase, +1, ...),
-- each one self-contained: it starts by (re)setting everything that it controls.

-- JSON Kafka payload looks like:
-- { 
--   "messageId": "ABCD1234",  
--   "type": "Network", 
--   "connectionPointId": "12345678901", 
--   "batterymRID": "12345678901aabbccddeeffgghhjjkkm", 
--   "creationTime": "2026-11-01T00:00:00+11:00", 
--   "publishTime": "2026-11-01T00:01:00+11:00", 
--   "publishDate": "2026-11-01", 
--   "intervalDuration": 300, 
--   "intervals": [ 
--     { "intervalId": 1, "minActivePower": 0, "maxActivePower": 5000, "targetActivePower": 2500, "minEnergy": 180000, "maxEnergy": 180000 }, 
--     { "intervalId": 2, "minActivePower": -3000, "maxActivePower": 0, "targetActivePower": -1500, "stateOfEnergyWh": 160000 }, 
--     { "intervalId": 3, "minActivePower": 0, "maxActivePower": 5000, "targetActivePower": 3000, "stateOfEnergyWh": 190000 }, 
--     . . . . . . .  
--   ] 
-- 
-- }

local ScheduleBase = 1   -- the schedule index of the first chunk
local Priority = 45      -- 1815.2 AO3002 (lower is higher priority)
local MaxSteps = 100

-- 1815.2 points
local AO = {EDIT = 3000, ID = 3001, PRIORITY = 3002, START_DATE = 3003, START_TIME = 3004, STOP_DATE = 3005, STOP_TIME = 3006,
	REPEAT = 3007, REPEAT_UNITS = 3008, NUM_POINTS = 3009, BODY = 3010}
local BO = {SUBMIT = 3000, ENABLE = 3001}
-- Limit Active Power (watts): AO509 max generation (or min consumption), AO510 min generation (or max consumption)
-- Charge/Discharge active power target in watts: AO500 (positive discharges)
local LIMIT_MAX_W, LIMIT_MIN_W, TARGET_W = 509, 510, 500
local LIMIT_USE_WATTS, LIMIT_ENABLE, TARGET_ENABLE = 45, 17, 18 -- BOs

local SET_AO, SET_BO, STOP = 1, 2, 3
local DAY_MS = 86400000

local function ao(index, value)
	return {EventType = odc.EventType.AnalogOutputDouble64, Index = index,
		Payload = {Value = value, CommandStatus = odc.CommandStatus.SUCCESS}}
end

local function bo(index, on)
	return {EventType = odc.EventType.ControlRelayOutputBlock, Index = index,
		Payload = {ControlCode = on and odc.ControlCode.LATCH_ON or odc.ControlCode.LATCH_OFF,
			Count = 1, msOnTime = 0, msOffTime = 0, CommandStatus = odc.CommandStatus.SUCCESS}}
end

-- the numeric UTC offset of a timestamp, to put on the local date
local function offset_of(timestamp)
	return string.match(timestamp, "([+-]%d%d:%d%d)$") or "Z"
end

local function schedule_events(index, id, start_ms, stop_ms, steps)
	local events = {
		ao(AO.EDIT, index), ao(AO.ID, id), ao(AO.PRIORITY, Priority),
		ao(AO.START_DATE, start_ms // DAY_MS), ao(AO.START_TIME, start_ms % DAY_MS),
		ao(AO.STOP_DATE, stop_ms // DAY_MS), ao(AO.STOP_TIME, stop_ms % DAY_MS),
		ao(AO.REPEAT, 0), ao(AO.REPEAT_UNITS, 0), ao(AO.NUM_POINTS, #steps)}
	for i, step in ipairs(steps) do
		local first = AO.BODY + 4 * (i - 1)
		events[#events + 1] = ao(first, step.offset)
		events[#events + 1] = ao(first + 1, step.action)
		events[#events + 1] = ao(first + 2, step.index)
		events[#events + 1] = ao(first + 3, step.value)
	end
	events[#events + 1] = bo(BO.SUBMIT, true)
	events[#events + 1] = bo(BO.ENABLE, true)
	return events
end

function deserialise(payload, key, hint)
	local doe = odc.DecodeJSON(payload)
	if type(doe) ~= "table" or type(doe.intervals) ~= "table" or #doe.intervals == 0
		or type(doe.publishDate) ~= "string" or type(doe.publishTime) ~= "string" or type(doe.intervalDuration) ~= "number" then
		odc.log.error("DOE message is missing publishDate, publishTime, intervalDuration or intervals")
		return nil
	end

	local duration = math.tointeger(doe.intervalDuration)
	local day_start = odc.msSinceEpoch(doe.publishDate .. "T00:00:00" .. offset_of(doe.publishTime), {})
	local published = odc.msSinceEpoch(doe.publishTime, {})
	if not duration or duration <= 0 or not day_start or not published then
		odc.log.error("DOE message has an invalid intervalDuration, publishDate or publishTime")
		return nil
	end
	local id = published // 1000
	local has_target = false
	for _, interval in ipairs(doe.intervals) do
		has_target = has_target or interval.targetActivePower ~= nil
	end

	local steps, chunk_start, previous, last_end = nil, 0, nil, 0
	local function open_chunk(offset)
		chunk_start, previous = offset, {}
		steps = {{offset = 0, action = SET_BO, index = LIMIT_USE_WATTS, value = 1},
			{offset = 0, action = SET_BO, index = LIMIT_ENABLE, value = 1}}
		if has_target then
			steps[#steps + 1] = {offset = 0, action = SET_BO, index = TARGET_ENABLE, value = 1}
		end
	end
	local chunks = {}
	open_chunk(0)
	local function flush()
		chunks[#chunks + 1] = {steps = steps, start = chunk_start, stop = last_end}
	end
	for _, interval in ipairs(doe.intervals) do
		local n = math.tointeger(interval.intervalId)
		if not n or n < 1 then
			odc.log.error("DOE interval has an invalid intervalId")
			return nil
		end
		local offset = (n - 1) * duration
		local wanted = {{LIMIT_MAX_W, interval.maxActivePower}, {LIMIT_MIN_W, interval.minActivePower}, {TARGET_W, interval.targetActivePower}}
		local changed = {}
		for _, w in ipairs(wanted) do
			if w[2] ~= nil and previous[w[1]] ~= w[2] then
				changed[#changed + 1] = w
			end
		end
		-- leave room for the stop step
		if #changed > 0 and #steps + #changed + 1 > MaxSteps then
			flush()
			open_chunk(offset)
			changed = {}
			for _, w in ipairs(wanted) do
				if w[2] ~= nil then
					changed[#changed + 1] = w
				end
			end
		end
		for _, w in ipairs(changed) do
			steps[#steps + 1] = {offset = offset - chunk_start, action = SET_AO, index = w[1], value = w[2]}
			previous[w[1]] = w[2]
		end
		last_end = offset + duration
	end
	flush()

	local events = {}
	for c, chunk in ipairs(chunks) do
		chunk.steps[#chunk.steps + 1] = {offset = chunk.stop - chunk.start, action = STOP, index = -1, value = 0}
		local start_ms = day_start + chunk.start * 1000
		local stop_ms = day_start + chunk.stop * 1000
		for _, e in ipairs(schedule_events(ScheduleBase + c - 1, id, start_ms, stop_ms, chunk.steps)) do
			events[#events + 1] = e
		end
	end
	return events
end
