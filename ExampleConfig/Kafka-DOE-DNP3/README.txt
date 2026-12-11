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
then connect it to a DNP3 master with those indexes configured as outputs.

The point numbers, priority and first schedule index are at the top of the script.
Note that 1815.2 section 6.1.4.2 gives the schedule start/stop times in milliseconds but Annex A
shows seconds; the script follows the clause (milliseconds).

The events are published in order, but nothing waits for an outstation to accept one before the next is sent.
