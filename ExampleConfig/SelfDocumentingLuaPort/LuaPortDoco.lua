-- (The network objects, odc.TCPSocket, odc.TLSSocket, odc.HTTPServer, odc.HTTPClient and odc.HTTP, are documented in
--  Code/Libs/LuaWrappers/README.md, with the NetEnabled setting that decides which scripts get them.)

--opendatacon mandates an Enable() function
function Enable()
	odc.log.info("Enable()");
  open_for_business_example();
	return;
end

--opendatacon mandates a Disable() function
function Disable()
	odc.log.info("Disable()");
  closed_for_business_example();
	return;
end

--opendatacon mandates a Build() function
--when called, it's a good time to process config and initialise things etc.
function Build()
  -- The port config from the opendatacon conf file is available as a Lua table
	odc.log.info("Build()");
  process_config_example();
	return;
end

--opendatacon mandates an Event() function so you can receive events
function Event(EventInfo, SenderName, StatusCallback)
	odc.log.info("Event(): EventType ".. odc.ToString.EventType(EventInfo.EventType)..
            ", Index "..EventInfo.Index..
            ", Timestamp "..odc.msSinceEpochToDateTime(EventInfo.Timestamp)..
            ", QualityFlags "..odc.ToString.QualityFlags(EventInfo.QualityFlags)..
            ", Payload "..odc.EncodeJSON(EventInfo.Payload)..
            ", SenderName "..SenderName);
         
  if EventInfo.EventType == odc.EventType.ConnectState and EventInfo.Payload == odc.ConnectState.PORT_UP then
    -- there's another port out there
    do_example_stuff();
  end
  
  StatusCallback(odc.CommandStatus.SUCCESS);
  return;
end

--------------------- Functions below are just for the purposes of this demo LuaPort
--------------------- Only the four functions above are needed by the opendatacon port interface

function do_example_stuff()
  -- There's a bunch of enum values you can access, and logging functions
  odc.log.critical("EventType.Analog : " .. odc.EventType.Analog);
  odc.log.error("EventType.Binary : " .. odc.EventType.Binary);
  odc.log.warning("CommandStatus.SUCCESS : " .. odc.CommandStatus.SUCCESS);
  odc.log.info("QualityFlag.COMM_LOST : " .. odc.QualityFlag.COMM_LOST);
  odc.log.debug("QualityFlag.RESTART : " .. odc.QualityFlag.RESTART);
  odc.log.trace("ControlCode.PULSE_ON : " .. odc.ControlCode.PULSE_ON);
  
  -- You can check if a log level is currently enabled if you want to avoid building an expensive log message
  if odc.log.level.ShouldLog(odc.log.level.debug) then
    --this code path isn't evaluated unless debug messages are enabled
    local msg = "pretend this message is expensive to generate";
    odc.log.debug(msg);
  else
    odc.log.info("debug logging isn't enabled");
  end
  
  --Quality flags can be combined (it's just bitwise OR convenience function)
  local Q = odc.QualityFlags(odc.QualityFlag.COMM_LOST,odc.QualityFlag.RESTART);
  odc.log.info("QualityFlags() returns " .. Q .. ": " .. odc.ToString.QualityFlags(Q));
  
  -- Datetime helpers default to local time and the legacy format (%e = milliseconds).
  local DT = odc.msSinceEpochToDateTime(odc.msSinceEpoch());
  odc.log.info("msSinceEpochToDateTime() returns "..DT);

  -- The optional third boolean selects UTC on the legacy interface.
  local epoch = odc.msSinceEpoch("1970-01-01 00:00:00.000", nil, true);
  local utc_text = odc.msSinceEpochToDateTime(epoch, nil, true);
  odc.log.info("UTC epoch: "..utc_text);

  -- New options default to UTC RFC 3339; named zones apply their DST rules.
  local timestamp = odc.msSinceEpochToDateTime(1705320000123, {zone = "Australia/Sydney"});
  local same_instant = odc.msSinceEpoch(timestamp, {zone = "Australia/Sydney"});
  odc.log.info(timestamp.." is epoch milliseconds "..same_instant);

  -- Offset-free wall times require a zone. Repeated DST times need a policy.
  local repeated = odc.msSinceEpoch("2024-11-03 01:30:00.000", {
    zone = "America/New_York",
    format = "%F %T",
    ambiguous = "latest"
  });
  odc.log.info("Latest occurrence of repeated local time: "..repeated);

  -- Chrono %e means day of month. Select legacy style for old %e milliseconds.
  local legacy_text = odc.msSinceEpochToDateTime(1705320000123, {
    zone = "UTC",
    format = "%Y-%m-%d %H:%M:%S.%e",
    style = "legacy"
  });
  odc.log.info("Legacy formatted time: "..legacy_text);

  -- Legacy callers may still supply a custom format positionally.
  local some_time_fmt1 = "09/02/1983 @ 13:42:01.234";
  local some_time_msse = odc.msSinceEpoch(some_time_fmt1,"%d/%m/%Y @ %H:%M:%S.%e");
  local some_time_fmt2 = odc.msSinceEpochToDateTime(some_time_msse, "%H-%M-%S.%e ON %Y-%m-%d");
  odc.log.info(some_time_fmt1.." reformatted as "..some_time_fmt2);
  
  -- If you need to decode JSON strings,
  -- Just like the port config was converted to a table, the function is here for general usage
  local SomeJSON = '{"this" : ["is", "a" , "json", "string",{"test" : 42}], "empty" : {}, "nada" : null, "float" : 0.12345}';
  local TableFromJSON = odc.DecodeJSON(SomeJSON);
  -- and if you need to encode json (handy for dumping tables for debugging)
  PrettyPrintJSON = true;
  local JSONFromTable = odc.EncodeJSON(TableFromJSON);
  -- an optional second argument limits the nesting depth (default 128; root counts as 1); deeper tables and cycles become "ERROR_MAX_DEPTH"
  local Shallow = odc.EncodeJSON(TableFromJSON, 2);
  
  odc.log.info("JSON: "..SomeJSON);
  odc.log.info("JSON after decode and re-encode with formatting: "..JSONFromTable);
  
  --little helpers if you're sending/receiving binary OctetString payloads
  local MyHexString = odc.String2Hex("raw string");
  local MyRawString = odc.Hex2String(MyHexString);
  odc.log.info("'raw string' =>String2Hex=> '"..MyHexString.."' =>Hex2String=> '"..MyRawString.."'");
  --with binary
  local MyBinHexString = odc.String2Hex(string.char(0xff, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55));
  odc.log.info("String2Hex(string.char(0xff, 0x00, 0x11, 0x22, 0x33, 0x44, 0x55)) returns "..MyBinHexString);
  local NotHex = "abcdefgh";
  local TryAnyway = odc.Hex2String(NotHex);
  if TryAnyway == nil then odc.log.error(string.format("'%s' is not a hex string",NotHex)) end
  
  --example publish a Binary event
  local MyEventInfo = {};
  MyEventInfo.EventType = odc.EventType.Binary;
  MyEventInfo.Index = 345;
  --let SourcePort, QualityFlags and Timestamp default
  MyEventInfo.Payload = false;
  odc.PublishEvent(MyEventInfo); --leaving out the optional second parameter
  
  --example publish a DoubleBitBinary event
  local DBBEvt =
  {
    EventType = odc.EventType.DoubleBitBinary,
    Index = 999,
    SourcePort = "Spoof",
    QualityFlags = odc.QualityFlags(odc.QualityFlag.ONLINE,odc.QualityFlag.LOCAL_FORCED),
    Timestamp = "2023-06-19 19:22:27.645", --either ms since epoch (system clock epoch) or %Y-%m-%d %H:%M:%S.%e
    --DoubleBitBinary payload needs First and Second
    Payload =
    {
      First = true,
      Second = true
    }
  };
  --If you want a callback from the destination
  local MyStatusCB = function(cmd_stat) odc.log.trace("DBBEvt callback result "..odc.ToString.CommandStatus(cmd_stat)) end;
  odc.PublishEvent(DBBEvt, MyStatusCB);
  
  --for a more complex event type, use MakePayload to get a default, then just change what you want:
  local MyControlEvent =
  {
    EventType = odc.EventType.ControlRelayOutputBlock,
    Index = 555,
    Payload = odc.MakePayload.ControlRelayOutputBlock()
  };
  
  MyControlEvent.Payload.ControlCode = odc.ControlCode.PULSE_ON;
  odc.log.info("Payload constructed: "..odc.EncodeJSON(MyControlEvent.Payload));
  odc.PublishEvent(MyControlEvent);
  
  --help to find yourself in the world
  odc.log.info("ScriptDir path: "..odc.GetPath.ScriptDir());
  odc.log.info("WorkingDir path: "..odc.GetPath.WorkingDir());
  odc.log.info("ExecutableDir path: "..odc.GetPath.ExecutableDir());
  odc.log.info("LibraryDir path: "..odc.GetPath.LibraryDir());
  
  -- recommend using absolute paths for lua dependencies
  -- the helpers return absolute paths with native separators
  --, and you can build onto the path with args
  local my_absolute_module_dir = odc.GetPath.ScriptDir("my_modules","?.lua");
  package.path = my_absolute_module_dir .. ";" .. package.path;
  
  -- Use pcall to attempt the 'require' safely
  local success, my_hello_module = pcall(require, "hello");
  if success then
      my_hello_module.go();
  else
      odc.log.error("Failed to load module 'hello': " .. my_hello_module);
  end
  
  -- odc provides helpers for spawning processes too
  -- they differ from io.popen() and os.execute() in a few ways:
  --   non-blocking, gives you the spawned PID directly,
  --   doesn't leak file handles, doesn't require a shell
  --   and most importantly - safe to call from a multi-threaded application
  local pid_d, pid_a, cmdin, cmdout, cmderr;
  local sep = package.config:sub(1,1); -- for figuring out the platform we're on
  if sep == "\\" then
    -- Windows
    pid_d = odc.SpawnDetached('cmd.exe /C "sleep 60"');
    pid_a, cmdin, cmdout, cmderr = odc.SpawnAttached('cmd.exe /C "echo Hello"');
  else
    -- POSIX
    pid_d = odc.SpawnDetached('sleep', '60');
    pid_a, cmdin, cmdout, cmderr = odc.SpawnAttached('echo','Hello');
  end
  if pid_d == nil then
    odc.log.error("Failed to SpawnDetached().");
  else
    odc.log.info("SpawnDetached() PID: " .. pid_d);
    running = odc.KillPid(pid_d); --default signal 0 (checks if the process is still running)
    if running then
      odc.KillPid(pid_d,odc.Kill.SIGTERM);
    end
  end
  if cmdout == nil then
    odc.log.error("Failed to SpawnAttached().");
  else
    odc.log.info("SpawnAttached() PID: " .. pid_a);
    exited,status = odc.WaitPid(pid_a,true); --nohang true : non-blocking
    if not exited then
      _, status = odc.WaitPid(pid_a); --nohang false : blocks til exit
    end
    odc.log.info("PID "..pid_a.." exited with status "..status);
    --read output
    local out_str = cmdout:read("*a");
    odc.log.info("  STDOUT: "..out_str);
  end
  -- using os.execute() or io.popen() is blocked
  os.execute("echo hello"); --logs an error
  io.popen("echo hello"); --logs an error
  
  -- odc has a helper for running coroutines
  local cancelCoroutine = odc.msCoroutineLoop(coroutine.wrap
    (
      function()
        -- you can use simple flow control, including loops
        -- without blocking other execution, by yielding
        for i=1,5 do
          odc.log.info("Coroutine loop "..tostring(i));
          coroutine.yield(100); --execution will resume after 100 ms
          -- you could even yield for zero ms to resume as soon as possible after any other pending calls 
        end
      end
    ));

  odc.log.info("Here's everything under 'odc' for good measure: "..odc.EncodeJSON(odc));
  odc.log.info("...Plus all the default payloads from odc.MakePayload(): "..dump_default_payloads_json());

  translation_example();
end

-- Event translation (see Code/Libs/ODC/TranslationConfig.md for the config, and Code/Libs/LuaWrappers/README.md)
function translation_example()
  local AnEvent = { EventType = odc.EventType.Analog, Index = 3, Payload = 230.5 };
  -- one-off formatting of an event with a template, or a CBOR layout (given as JSON text)
  odc.log.info("FillTemplate: "..odc.FillTemplate("<EVENTTYPE> <INDEX> = <PAYLOAD>", AnEvent));
  odc.log.info("CBOREncode: "..odc.String2Hex(odc.CBOREncode('["<INDEX>", "<PAYLOAD>"]', AnEvent)));

  -- a whole translation engine, like a KafkaPort's: the config is a table (or JSON text) with the same options
  -- results come to the callbacks later (never from inside the call), on this script's strand
  local Engine = odc.Translation{
    config = {
      Codecs = { csv = { Type = "Template", Template = "<EVENTTYPE>,<INDEX>,<PAYLOAD>" } },
      DefaultPayloadCodec = "csv",
      DefaultChannel = "readings",
      -- no point map, and no key: DYNAMIC lets a message be read by what's in it
      KeyClashDetection = "DYNAMIC"
    },
    on_message = function(t, msg)
      odc.log.info("Translation message on "..msg.channel..": "..msg.value);
      -- and back again; the cookie comes back with the events
      local ok, err = t:deserialise(msg.channel, msg.key, msg.value, nil, "my cookie");
      if not ok then odc.log.error("deserialise: "..tostring(err)) end
    end,
    on_events = function(t, events, dynamic, cookie)
      odc.log.info("Translation events: "..#events.." ("..tostring(cookie)..")");
      -- what was fed has been processed: close it. (A port drains its engines in Disable(), and closes them when that's done:
      -- nothing is closed for the script.)
      t:drain(function(t) t:close() end);
    end,
    on_error = function(t, err) odc.log.error("Translation: "..err) end
  };
  Engine:serialise(AnEvent);

  -- the lua-protobuf modules: pb (descriptors, encode, decode), pb.io, pb.conv, pb.slice, pb.buffer and protoc (parses .proto text)
  local pb, protoc = require "pb", require "protoc";
  assert(protoc.new():load('syntax = "proto3"; message Reading { int32 index = 1; double value = 2; }'));
  local bytes = pb.encode("Reading", { index = 3, value = 230.5 });
  odc.log.info("Protobuf: "..pb.tohex(bytes).." decodes to value "..pb.decode("Reading", bytes).value);
end
   
function open_for_business_example()
  local PortUpEvent = { EventType = odc.EventType.ConnectState, Payload = odc.ConnectState.PORT_UP };
  local ConnectedEvent = { EventType = odc.EventType.ConnectState, Payload = odc.ConnectState.CONNECTED };
  odc.PublishEvent(PortUpEvent);
  odc.PublishEvent(ConnectedEvent);
  --setting a timer here. Be sure to cancel it if we close for business, or we'll make everyone wait!
  TimerCancel = odc.msTimerCallback(10000,function(err_code)odc.log.info("Timer: "..err_code)end);
end

function closed_for_business_example()
  local DisconnectedEvent = { EventType = odc.EventType.ConnectState, Payload = odc.ConnectState.DISCONNECTED };
  local PortDownEvent = { EventType = odc.EventType.ConnectState, Payload = odc.ConnectState.PORT_DOWN };
  odc.PublishEvent(DisconnectedEvent);
  odc.PublishEvent(PortDownEvent);
  TimerCancel();
end

function process_config_example()
  local conf = odc.Config;
  local serialised_as_json = odc.EncodeJSON(conf);
  odc.log.info("Turned my config back into JSON : "..serialised_as_json);
end

function dump_default_payloads_json()
  EventTypeNames = get_sorted_keys(odc.EventType);
  AllPayloads = "";
  for _,ETName in pairs(EventTypeNames) do
    AllPayloads = AllPayloads.."\n"..ETName.." => "..odc.EncodeJSON(odc.MakePayload[ETName]());
  end
  return AllPayloads;
end

function get_sorted_keys(Tab)
  local n=1; local ks = {};
  for k,_ in pairs(Tab) do
    ks[n] = k;
    n=n+1;
  end
  table.sort(ks);
  return ks;
end




