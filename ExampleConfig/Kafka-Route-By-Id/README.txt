Routing events to different ports by the id in a Kafka message
==============================================================

Messages on topic "battery-setpoints" have a null key, and look like:

  {"Id":"ES00000001.BatterySetPoint","Val":100}
  {"Id":"ES00000002.BatterySetPoint","Val":100}

Both ids are the same type and index (Analog 0) in ODC, but we want them delivered to different ports:
ES00000001 to ES1Out (JSON client to port 2598) and ES00000002 to ES2Out (port 2599).

Sender vs SourcePort
--------------------
  Sender      The name of the port that published the event to the connector. Set by the framework, always the
              publishing port's name. A connection joins a Sender to a destination.
              It isn't part of EventInfo, and a port can't make events appear to come from another sender.
  SourcePort  A string tag *inside* the event (EventInfo::SourcePort). Whatever the port or deserialiser sets
              (the KafkaPort consumer sets it from the message, or the point's "Source", or else its own name).
              A connection can route on it with "EventSourceRestriction". It's also data: for the producer's point
              lookup (PointTranslationSource), for logs, and for transforms to look at.

So there are three ways to do it:

  Sender routing       opendatacon.sender.conf       One consumer port per destination, and no restriction needed.
  SourcePort routing   opendatacon.sourceport.conf   One consumer port and one connector. Each connection has an
                                                     "EventSourceRestriction" with the SourcePort it carries.
  Chained connectors   opendatacon.chained.conf      As SourcePort routing, but to a connector per destination,
                                                     so each destination can have its own transforms.

Sender routing: ES1Consumer and ES2Consumer subscribe to the same topic with different consumer groups, so each
reads every message. Each has only its own point in its PointTranslationMap, so it ignores the other's messages
(with an error in the log for each one: it can't tell which point it is, so it can't translate it).

SourcePort routing: a single Consumer has both points. They have the same index and type, so each has a "Source",
and "PointTranslationSource": "SourcePort" makes the Source part of the point's identity and set it as the event's
SourcePort. Each connection from Consumer has an "EventSourceRestriction" of the Source it should carry, so an event
only goes to the connection that matches, and a message for an id that matches no connection is dropped. There's
no transform and no second consumer. Events a port publishes with its own name as the SourcePort (like the
JSON clients' connection state, which is what makes the consumer start consuming) pass every restriction of
that port's connections.

Chained connectors: Consumer connects to a Fanout connector, restricted by SourcePort, and Fanout connects to a
connector per destination. Each destination connector has its own transform (here an IndexOffset of 1000 or 2000,
with Sender "Fanout"). A connector sees the connector that sent it an event as the sender, and the restriction applies
at each hop. So the ES1Out and ES2Out names are listed in the restrictions on the Fanout connections: the connection
state events the JSON clients publish arrive from ConnectorES1 with ES1Out as their SourcePort, and they would be
dropped otherwise, and the consumer would never see any demand.

Run (from this folder; the consumers only consume while something downstream is connected):
  sudo docker compose up -d
  nc -l 2598 &   nc -l 2599 &                       (or any JSON servers: the JSON clients connect to them)
  opendatacon -c opendatacon.sender.conf            (or opendatacon.sourceport.conf, or opendatacon.chained.conf)

Then:
  for i in 1 2; do echo "{\"Id\":\"ES0000000$i.BatterySetPoint\",\"Val\":10$i}" ; done | \
    docker exec -i broker kafka-console-producer --bootstrap-server localhost:9092 --topic battery-setpoints
Port 2598 should only see Val 101 and port 2599 only Val 102.
With opendatacon.chained.conf they're also at Index 1000 and 2000.
