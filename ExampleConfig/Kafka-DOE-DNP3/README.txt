Kafka dynamic operating envelope (DOE) -> IEEE 1815.2 schedule

DOESchedule.lua is the script of a Lua codec, which the KafkaConsumer uses as its DefaultPayloadCodec:

  "DefaultPayloadCodec" : { "Type" : "Lua", "File" : "DOESchedule.lua" },
  "KeyClashDetection" : "DYNAMIC"

One DOE message
becomes the ordered DNP3 writes that create and enable schedules (IEEE 1815.2 section 6.1.4):

  AO3000 select schedule, AO3001-AO3009 header, AO3010+ steps (4 AOs each), BO3000 submit, BO3001 enable

Each interval's maxActivePower, minActivePower and targetActivePower set (when they change)
  AO509 / AO510 (Limit Active Power, watts) and AO500 (Charge/Discharge target, watts)
and the first steps select watts (BO45) and enable the functions (BO17, BO18).
A schedule holds 100 steps, so a long DOE is split over several schedules (AO3000 = 1, 2, ...).

The events are AnalogOutputDouble64 and ControlRelayOutputBlock, with the DNP3 point number as their Index.
With KeyClashDetection DYNAMIC (or a KafkaConsumer point map entry) the topic reaches the script,
then connect it to a DNP3 master with those indexes configured as outputs. opendatacon.conf has them, with the master.

The script waits for the outstation (1815.2 6.1.4.3, section by section), one schedule at a time:

  1. edit:    AO3000 select, and the script waits for the outstation to accept it (the header and steps are written to the selected
              schedule, so they aren't sent if it's refused). Then the header and the steps, all together. The next phase starts when
              every command has succeeded (the master's result for each comes back to the script: that's what on_status is for).
  2. submit:  BO3000. Then it waits for the schedule to be validated: AI3010 = 3 or BI3000 = 1.
              AI3010 = 10 or 11 (invalid, or in error), or no answer in time, is a failure.
  3. enable:  AO3000 select again (waited for), then BO3001. Then it waits for AI3010 = 4 or BI3001 = 1.

A failed phase is tried again from the edit phase (Retries times, at the top of the script), and then the DOE is given up
and logged. A new DOE message replaces the one that's running. The Kafka record is finished when the schedules are enabled,
or the DOE is given up (MaxRecordsInFlight in opendatacon.conf makes that the number of DOEs that are in progress).

How it's done: DOESchedule.lua defines deserialise() (the DOE message), and serialise() (the events that the DNP3 master reports:
AI3010, BI3000 and BI3001). A Lua codec that has both is one codec, and a KafkaConsumer gives it the events that it's given.
deserialise() takes the done argument, and calls it at the end of the sequence. See the Lua section of TranslationConfig.md.

The point numbers, priority, first schedule index, waits and retries are at the top of the script.
Note that 1815.2 section 6.1.4.2 gives the schedule start/stop times in milliseconds but Annex A
shows seconds; the script follows the clause (milliseconds).

The header and the steps (up to 410 AOs) are published together, not one at a time, and the script waits for all their results (on_status).
Set MaxCommandBatchPeriodms and MaxCommandBatchCount on the DNP3 master (opendatacon.conf has them), so that the master
sends them in a few requests. With batching off, every command is a request of its own.
