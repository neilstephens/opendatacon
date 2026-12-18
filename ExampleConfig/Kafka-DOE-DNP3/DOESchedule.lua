-- Kafka DOE (dynamic operating envelope) -> IEEE 1815.2 schedule.
--
-- A DOE message is made into schedules in a DNP3 outstation (1815.2 6.1.4), and the script waits for the outstation at each step:
--
--   1. edit:    select the schedule (AO3000) and wait for the outstation to accept that: what follows is written to the selected schedule,
--               so it isn't sent if the selection is refused. Then the header (AO3001-AO3009) and the steps (4 AOs each from AO3010),
--               in one burst of commands (the DNP3 master batches them): the next phase starts when every command has succeeded.
--   2. submit:  BO3000. Then wait for the outstation to say that the schedule is validated (AI3010 = 3, BI3000 = 1).
--               It's a failure if it says invalid or in error (AI3010 = 10 or 11), or if it doesn't answer in time.
--   3. enable:  select the schedule again (AO3000, waited for), then BO3001. Then wait for it to be enabled (AI3010 = 4, BI3001 = 1).
--
-- A schedule has 100 steps at most, so a long DOE is several schedules (AO3000 = ScheduleBase, +1, ...), one after the other.
-- A failed phase is tried again from the edit phase (Retries times), and then the DOE is abandoned and logged.
-- A new DOE message replaces the one that's running.
--
-- The script is both a deserialiser (the DOE messages from Kafka) and a serialiser (what the DNP3 master publishes comes to it, so that
-- it can see the outstation's feedback: AI3010, BI3000 and BI3001). KafkaConsumer gives events to a Lua codec that has both.
-- deserialise() is done (and so is the Kafka record) when the DOE has been enabled, or abandoned.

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

-- how long to wait, and how many times to try again
local CommandTimeoutMs = 60000    -- for the commands of a phase to have a result
local ValidateTimeoutMs = 30000   -- for the outstation to say that the schedule is validated
local EnableTimeoutMs = 30000     -- and enabled
local Retries = 3

-- 1815.2 points
local AO = {EDIT = 3000, ID = 3001, PRIORITY = 3002, START_DATE = 3003, START_TIME = 3004, STOP_DATE = 3005, STOP_TIME = 3006,
	REPEAT = 3007, REPEAT_UNITS = 3008, NUM_POINTS = 3009, BODY = 3010}
local BO = {SUBMIT = 3000, ENABLE = 3001}
-- what the outstation reports (the master publishes them as events)
local AI_STATUS = 3010                 -- selected schedule status: 1 editing, 2 submitted, 3 validated, 4 enabled, 10 invalid, 11 error
local BI_VALIDATED, BI_ENABLED = 3000, 3001
local STATUS_VALIDATED, STATUS_ENABLED, STATUS_INVALID, STATUS_ERROR = 3, 4, 10, 11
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

-- the commands of a schedule, in the phases that are waited for
local function schedule_phases(index, id, start_ms, stop_ms, steps)
	local edit = {
		ao(AO.ID, id), ao(AO.PRIORITY, Priority),
		ao(AO.START_DATE, start_ms // DAY_MS), ao(AO.START_TIME, start_ms % DAY_MS),
		ao(AO.STOP_DATE, stop_ms // DAY_MS), ao(AO.STOP_TIME, stop_ms % DAY_MS),
		ao(AO.REPEAT, 0), ao(AO.REPEAT_UNITS, 0), ao(AO.NUM_POINTS, #steps)}
	for i, step in ipairs(steps) do
		local first = AO.BODY + 4 * (i - 1)
		edit[#edit + 1] = ao(first, step.offset)
		edit[#edit + 1] = ao(first + 1, step.action)
		edit[#edit + 1] = ao(first + 2, step.index)
		edit[#edit + 1] = ao(first + 3, step.value)
	end
	return {index = index, select = {ao(AO.EDIT, index)}, edit = edit, submit = {bo(BO.SUBMIT, true)}, enable = {bo(BO.ENABLE, true)}}
end

-- the schedules (as phases) that a DOE message makes. Returns nil and the reason if it isn't a good message.
local function schedules_of(payload)
	local doe = odc.DecodeJSON(payload)
	if type(doe) ~= "table" or type(doe.intervals) ~= "table" or #doe.intervals == 0
		or type(doe.publishDate) ~= "string" or type(doe.publishTime) ~= "string" or type(doe.intervalDuration) ~= "number" then
		return nil, "the message is missing publishDate, publishTime, intervalDuration or intervals"
	end

	local duration = math.tointeger(doe.intervalDuration)
	local day_start = odc.msSinceEpoch(doe.publishDate .. "T00:00:00" .. offset_of(doe.publishTime), {})
	local published = odc.msSinceEpoch(doe.publishTime, {})
	if not duration or duration <= 0 or not day_start or not published then
		return nil, "the message has an invalid intervalDuration, publishDate or publishTime"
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
			return nil, "an interval has an invalid intervalId"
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

	local schedules = {}
	for c, chunk in ipairs(chunks) do
		chunk.steps[#chunk.steps + 1] = {offset = chunk.stop - chunk.start, action = STOP, index = -1, value = 0}
		schedules[c] = schedule_phases(ScheduleBase + c - 1, id, day_start + chunk.start * 1000, day_start + chunk.stop * 1000, chunk.steps)
	end
	return schedules
end

---------------------------------------------------------------------------------------------------------------------
-- the DOE that's running, and what the outstation has reported

local current = nil      -- the DOE: {schedules =, n =, attempt =, done =, waiting = function() -> "ok" | "failed" | nil}
local generation = 0     -- changes when the DOE does, so that a timer or a result that's late is ignored
local feedback = {}      -- the latest status, validated and enabled, as the outstation has reported them

local function finish(doe, ok, why)
	if current ~= doe then
		return
	end
	current, generation = nil, generation + 1
	if ok then
		odc.log.info("DOE: enabled " .. #doe.schedules .. " schedule(s)")
	else
		odc.log.error("DOE: abandoned at schedule " .. doe.schedules[doe.n].index .. ": " .. why)
	end
	doe.done(ok)
end

local phases = {}

-- the phase didn't work: from the edit phase again, or give up
local function retry(doe, why)
	doe.attempt = doe.attempt + 1
	if doe.attempt > Retries + 1 then
		finish(doe, false, why)
		return
	end
	odc.log.warning("DOE: schedule " .. doe.schedules[doe.n].index .. ": " .. why .. ". Trying again (" .. doe.attempt .. " of " .. Retries + 1 .. ")")
	phases.edit(doe)
end

-- Publishes the commands together, and calls then(ok) when all of them have a result, or the time's up
local function send(doe, commands, timeout_ms, then_)
	local gen = generation
	local pending, failed, finished = #commands, false, false
	local function conclude(ok)
		if finished or gen ~= generation then
			return
		end
		finished = true
		then_(ok)
	end
	local items = {}
	for i, command in ipairs(commands) do
		items[i] = {event = command, on_status = function(status)
			if status ~= odc.CommandStatus.SUCCESS then
				failed = true
			end
			pending = pending - 1
			if pending == 0 then
				conclude(not failed)
			end
		end}
	end
	odc.msTimerCallback(timeout_ms, function() conclude(false) end)
	odc.emit_events{items = items}
end

-- Calls check() when the outstation reports something, until it returns "ok" (then then_) or "failed" (retry), or the time's up
local function wait_for(doe, what, timeout_ms, check, then_)
	local gen = generation
	local concluded = false
	local function conclude(result, why)
		if concluded or gen ~= generation then
			return
		end
		concluded = true
		doe.waiting = nil
		if result == "ok" then
			then_()
		else
			retry(doe, why)
		end
	end
	doe.waiting = function()
		local result, why = check()
		if result then
			conclude(result, why)
		end
	end
	odc.msTimerCallback(timeout_ms, function() conclude("failed", "the outstation didn't say that the schedule was " .. what) end)
	doe.waiting()
end

-- Selects the schedule and waits for the result before going on: the commands that follow are for the selected schedule,
-- so if the outstation refuses (a schedule that's running, say) they mustn't be sent
local function select(doe, then_)
	feedback = {}
	send(doe, doe.schedules[doe.n].select, CommandTimeoutMs, function(ok)
		if ok then
			then_()
		else
			retry(doe, "the outstation didn't accept the selection of the schedule")
		end
	end)
end

function phases.edit(doe)
	local schedule = doe.schedules[doe.n]
	select(doe, function()
		send(doe, schedule.edit, CommandTimeoutMs, function(ok)
			if ok then
				phases.submit(doe)
			else
				retry(doe, "a command to edit the schedule failed")
			end
		end)
	end)
end

function phases.submit(doe)
	local schedule = doe.schedules[doe.n]
	feedback = {}
	send(doe, schedule.submit, CommandTimeoutMs, function(ok)
		if not ok then
			retry(doe, "the command to submit the schedule failed")
			return
		end
		wait_for(doe, "validated", ValidateTimeoutMs, function()
			if feedback.status == STATUS_INVALID or feedback.status == STATUS_ERROR then
				return "failed", "the outstation says that the schedule is " .. (feedback.status == STATUS_INVALID and "invalid" or "in error")
			end
			if feedback.status == STATUS_VALIDATED or feedback.validated == true then
				return "ok"
			end
		end, function() phases.enable(doe) end)
	end)
end

function phases.enable(doe)
	local schedule = doe.schedules[doe.n]
	select(doe, function()
		send(doe, schedule.enable, CommandTimeoutMs, function(ok)
			if not ok then
				retry(doe, "the command to enable the schedule failed")
				return
			end
			wait_for(doe, "enabled", EnableTimeoutMs, function()
				if feedback.status == STATUS_INVALID or feedback.status == STATUS_ERROR then
					return "failed", "the outstation says that the schedule is " .. (feedback.status == STATUS_INVALID and "invalid" or "in error")
				end
				if feedback.status == STATUS_ENABLED or feedback.enabled == true then
					return "ok"
				end
			end, function()
				odc.log.info("DOE: schedule " .. schedule.index .. " is enabled")
				if doe.n == #doe.schedules then
					finish(doe, true)
				else
					doe.n, doe.attempt = doe.n + 1, 1
					phases.edit(doe)
				end
			end)
		end)
	end)
end

---------------------------------------------------------------------------------------------------------------------
-- the interface of the codec: a DOE message is deserialised, and what the DNP3 master publishes is serialised (and not sent anywhere)

-- This function has the done argument: the script says when the message has been dealt with. (A function without it is done when it returns.)
function deserialise(payload, key, variant, done)
	if current then
		finish(current, false, "a newer DOE has replaced it")
	end
	local schedules, why = schedules_of(payload)
	if not schedules then
		odc.log.error("DOE message: " .. why)
		done(false)
		return
	end
	generation = generation + 1
	current = {schedules = schedules, n = 1, attempt = 1, done = done}
	odc.log.info("DOE: " .. #schedules .. " schedule(s) to make")
	phases.edit(current)
end

-- the feedback from the outstation
function serialise(context)
	local event = context.event
	if event.EventType == odc.EventType.Analog and event.Index == AI_STATUS then
		feedback.status = math.tointeger(event.Payload) or event.Payload
	elseif event.EventType == odc.EventType.Binary and event.Index == BI_VALIDATED then
		feedback.validated = event.Payload == true or event.Payload == 1
	elseif event.EventType == odc.EventType.Binary and event.Index == BI_ENABLED then
		feedback.enabled = event.Payload == true or event.Payload == 1
	else
		return
	end
	if current and current.waiting then
		current.waiting()
	end
end

-- the port is being disabled: nothing is waited for any more
function flush()
	if current then
		finish(current, false, "the port was disabled")
	end
end
