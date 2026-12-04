Kafka round trip where the point is identified by several <POINT:x> fields
==========================================================================

Sim -> KafkaProducer -> topic "point-fields" -> KafkaConsumer -> JSON (prints events)

Messages look like this, with a null/empty key:

  {"Site":"ES00000001","Device":"Battery","Name":"SetPoint","Value":100,"TS":1794378248563}

The messages don't carry an ODC index or event type. Each point in the PointTranslationMap has "Site", "Device"
and "Name" fields, and the template has a <POINT:x> placeholder for each. The consumer captures those values from
a message and looks up the one point with that combination, which gives it the event type, index (and source).
Matching is exact (case and whitespace sensitive). Two points with the same combination is a clash, handled by the
"KeyClashDetection" option (WARN by default: the first wins).

An index or event type in the payload (<INDEX>, <EVENTTYPE>), or a key that identifies the point, takes precedence
over the lookup. Messages that don't match any point are dropped, with an error in the log
("Failed to translate kafka record"; the lookup miss itself is only logged at debug level).

The KafkaConsumer only consumes while something downstream is connected (its "ServerType" is ONDEMAND by default).
Here that's the JSON client, which connects to a JSON server on port 2598 and sends the events it receives there
("PrintAllEvents"). So something has to be listening on that port before it will connect.

Run (from this folder):
  sudo docker compose up -d
  nc -l 2598 &                                      (or any JSON server: the JSON client connects to it)
  opendatacon

The Sim's four analogs go round the trip every second, and the events appear at port 2598 as Analog index 0 to 3.

Inject an external message (port 2598 should show Analog index 2, with value 240.5):
  echo '{"Site":"ES00000001","Device":"Grid","Name":"Voltage","Value":240.5,"TS":1794378248563}' | \
    docker exec --interactive broker kafka-console-producer --bootstrap-server localhost:9092 --topic point-fields

A message that doesn't match any point, for example with "Device":"Solar", is dropped, and an error is logged.
