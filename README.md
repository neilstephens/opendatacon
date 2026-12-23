
| Branch  | Github Actions Linux/Mac/Windows x86/x64/arm builds |
|---------|-----------------------------------------------------|
| develop |[![CI](https://github.com/neilstephens/opendatacon/actions/workflows/opendatacon.yml/badge.svg?branch=develop)](https://github.com/neilstephens/opendatacon/actions/workflows/opendatacon.yml)|
| master  |[![CI](https://github.com/neilstephens/opendatacon/actions/workflows/opendatacon.yml/badge.svg?branch=master)](https://github.com/neilstephens/opendatacon/actions/workflows/opendatacon.yml) |

## Table of contents

* [Quickstart](#quickstart)
* [Introduction](#introduction)
* [Core features](#core-features)
* [Building and Installing](#build-install)
* [Basic components](#basic-components)
    * [Ports](#ports)
    * [Connectors](#connectors)
        * [Connections](#connections)
        * [Transforms](#transforms)
    * [Plugins](#plugins)
    * [Extensibility](#extensibility)
* [Internal data structure](#internal-data-structure)
* [Configuration files and syntax](#configuration-files-and-syntax)
    * [Main configuration](#main-configuration)
    * [Keys](#keys)
    * [Port configuration](#port-configuration)
    * [Keys](#keys-1)
    * [Connector configuration](#connector-configuration)
    * [Keys](#keys-2)
    * [Config file keys](#config-file-keys)
    * [Connection configuration](#connection-configuration)
    * [Keys](#keys-3)
    * [Transform configuration](#transform-configuration)
    * [Keys](#keys-4)
        * [IndexOffset "Parameters"](#indexoffset-parameters)
        * [Threshold "Parameters"](#threshold-parameters)
        * [Rand "Parameters"](#rand-parameters)
* [Extensions](#extensions)
    * [DNP3 Port Library](#dnp3-port-library)
    * [Features](#features)
    * [Configuration](#configuration)
        * [DNP3 Master](#dnp3-master)
        * [Example](#example)
        * [Config file keys](#config-file-keys-1)
        * [DNP3 Outstation](#dnp3-outstation)
        * [Example](#example-1)
        * [Config file keys](#config-file-keys-2)
        * [Common keys to DNP3 Master and Outstation](#common-keys-to-dnp3-master-and-outstation)
    * [JSON Port Library](#json-port-library)
    * [Features](#features-1)
    * [Configuration](#configuration-1)
        * [JSON Client](#json-client)
        * [Example](#example-2)
        * [Config file keys](#config-file-keys-3)
    * [Elasticsearch](#elasticsearch)
* [C++ API](#c-api)
    * [Port](#port)
    * [Transform](#transform)
    * [User interface](#user-interface)
* [C API (`odc_c_api.h`)](#c-api-odc_c_apih)
    * [Version symbol](#version-symbol)
    * [Port module — required symbols](#port-module-required-symbols)
    * [Port module — optional symbols](#port-module-optional-symbols)
    * [Transform module — required symbols](#transform-module-required-symbols)
    * [UI plugin module — required symbols](#ui-plugin-module-required-symbols)
    * [Helper functions](#helper-functions-callable-from-c-code)
    * [Naming convention](#naming-convention)
    * [Template / quick-start](#template-quick-start)

## Quickstart

### Pre-built packages

* Download an installer from the [Releases](https://github.com/neilstephens/opendatacon/releases) page.
    * Look for the following in the package name to choose the right package - (OS)-(Arch)-(OS_ver):
        * OS: Operating System - either Linux, Darwin (for OSX), or Windows
        * Arch: Architecture - processor family, bits and/or extensions - x86/i386, x64/x86_64/AMD64, arm(hf|el) etc.
        * OS_ver: target platform details - this doesn't have to match your system exactly because most dependencies are bundled.
            * el9: RHEL 9 and compatible (the oldest supported Linux)
            * rpi: Raspbian linux
            * version numbers for OSX and Windows system/SDK.

* Windows builds require the the [x86 MSVC redistributable](https://aka.ms/vs/17/release/vc_redist.x86.exe) or [x64 MSVC redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe)

* Run the installer, accept the license conditions, choose where to install

* Optionally install as a windows service (--help on the commandline and look for -i)
* Optionally install the included init.d script (in the init dir where you installed) using your linux distro's tools

## Introduction

opendatacon is designed to be a flexible, highly configurable, modular application. It isn't intended to solve just a singular problem, but rather, provide a tool that can be configured and extended to solve a multitude of problems. This manual will explain core features, inbuilt features and packaged extensions.

## Core features

The minimal requirement of a data concentrator is to connect multiple data channels to single destination. opendatacon meets this requirement, but in a more generic way. It extends the definition to not only data 'concentration' but arbitrary data routing.

*   Combine or pass through any number (within operating system limits) of data interfaces (channels) to any number of other data interfaces. These interfaces are called ports in the context of opendatacon.
*   Ports translate from/to external protocols.
*   Data can be manipulated en-route. These manipulations are called transforms in the context of opendatacon.

These core features are abstract by design, to allow for extension. Some extensions are included in opendatacon, the features of which will be covered in corresponding sections of this manual.

The only real constraint to whether a particular data stream can be handled by opendatacon, is whether the data can be meaningfully 'wrapped' or translated to the internal data structure used by opendatacon. This is discussed further in the internal data structure section. Suffice to say that most SCADA data, irrespective of protocol, should not pose a problem due to the common nature of SCADA applications, and even arbitray binary data can be wrapped in the more general data types.

## Building and Installing

opendatacon uses the CMake build system.

### Build system requirements

*   CMake 3.21+
*   Modern C++20 compiler (currently developed under msvc, g++ and clang)
*   OpenSSL 3.0+ development files (needed for TLS, Kafka; `FULL=ON`)
*   Go 1.21+ (GoModbusPort), Python 3 development files (PyPort, deprecated), libmodbus (ModbusPort)

### Dependencies

Core dependencies are set up as git submodules and the default cmake config will auto download and use:

* ASIO: http://think-async.com/
* TCLAP: https://github.com/eile/tclap
* spdlog: https://github.com/gabime/spdlog

Plugin specific dependencies:

* DNP3Port: opendnp3 fork : https://github.com/neilstephens/opendnp3
    * default cmake config will auto download and build
* WebUI: https://gitlab.com/eidheim/Simple-Web-Server.git
    * default cmake config will auto download and build
    * When `WEBUI` is enabled, CMake downloads pinned, SHA256-verified browser assets from the npm registry (no npm installation is required). The assets are served locally, not from a CDN. Dependency pins and hashes are maintained in `Code/Plugins/WebUI/web-assets.cmake`, and licenses are installed under `www/vendor/licenses`. The UI uses native searchable multi-select controls rather than a separate select plugin.
    * To build offline, pre-populate CMake's FetchContent cache or supply extracted packages using `FETCHCONTENT_SOURCE_DIR_ODC_WEBUI_<NAME>`, with names `JQUERY`, `BOOTSTRAP`, `POPPER`, `DATATABLES`, `DATATABLES_STYLE`, `TREEVIEW`, and `ACE`. Source overrides are trusted local inputs and are not hash-verified by CMake. Update versions and archive hashes together, then test all WebUI pages and dynamically loaded editor assets.
* ModbusPort: libmodbus http://libmodbus.org/
    * available in most linux repos (try install libmodbus-dev or libmodbus-devel)
    * download and build yourself for windows - or search the net for binaries
* LuaPort, LuaTransform, LuaLogging, LuaUICommander, LuaCodecs
    * Lua! did you guess? http://www.lua.org

### CMake options

#### Optional components

* TESTS - Build tests
* WEBUI - Build the http(s) web user interface
* DNP3PORT - Build DNP3 Port
* JSONPORT - Build JSON Port
* PYPORT - Build Python Port (deprecated: use the Lua port)
* MODBUSPORT - Build Modbus Port
* SIMPORT - Build Simulation Port
* MD3PORT - Build MD3 Port
* CBPORT - Build Conitel-Baker Port
* ICCPPORT - Build ICCP (TASE.2) Port
* FILETRANSFERPORT - Build File Transfer Port
* LUAPORT - Build Lua Port
* KAFKAPORT - Build Kafka Port
* GOMODBUSPORT - Build Go Modbus Port
* LUATRANSFORM - Build Lua Transform
* LUALOGSINK - Build Lua log sink plugin
* LUAUICOMMANDER - Build Lua UI command script plugin
* CONSOLEUI - Build the console user interface

#### Other options

*   STATIC_LIBSTDC++ - link in libstdc++ statically
*   PACKAGE_LIBSTDC++ - optionally include libstdc++ shared library in installation package
*   PACKAGE_LIBMODBUS - include in the installation package 

#### Dependency search locations

If you don't want cmake to download/build for you, or you have manually installed in weird locations:

*   DNP3_HOME
*   ASIO_HOME
*   TCLAP_HOME
*   MODBUS_HOME 

#### Cross-compiler options

Cmake cross compiler toolchain files are supported. See the examples in the root of the source tree.

### Example setup

The following examples all create out-of-source build systems which is recommended.

#### MacOS build and install using Xcode
```
cmake . "-Bbuild-xcode" -G "Xcode" "-DFULL=ON"
```

#### Visual Studio build and install
The following demonstrates some custom dependency paths
```
cmake -B D:\odc\build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=D:\odc/build/install -G"Visual Studio 17 2022" -Ax64 -DCMAKE_CONFIGURATION_TYPES=Release -DMODBUS_HOME=c:\libmodbus\windows64 -DPYTHON_HOME=C:\Python\3.x\x64  -DFULL=ON
```

#### Ubuntu build and install using Makefiles

1.  Install build system and dependencies:
```
sudo apt-get install libmodbus-dev libssl-dev
```
2.  Create build system for desired environment
```
cmake . "-Bbuild-make" -G "Unix Makefiles" "-DFULL=ON"
```
3.  Build
```
cd build-make
make
```
4.  Install
```
sudo make install
```
5.  Optionally generate an installation package
```
make package
```

## Basic components
Here are some examples utilising the basic components for configuring opendatacon, to show how they fit together.

![one_to_one](https://github.com/neilstephens/wikiimages/raw/master/one_to_one.PNG)
Port 1 and port 2 are subscribed to each other by a single connection.

![one_to_two](https://github.com/neilstephens/wikiimages/raw/master/one_to_two.PNG)
Port 1 and port 2 are subscribed to each other. Port 1 and port 3 are also subscribed. Each has its own connection.

![one_to_one_transform](https://github.com/neilstephens/wikiimages/raw/master/one_to_one_transform.PNG)
Port 1 and port 2 are subscribed to each other by a single connection. There is a unidirectional transform affecting the data sent from port 1 to port 2.

![one_to_two_transform](https://github.com/neilstephens/wikiimages/raw/master/one_to_two_transform.PNG)
Port 1 and port 2 are subscribed to each other. Port 1 and port 3 are also subscribed. There is a unidirectional transform affecting the data sent from port 1 to port 2 and port 3. There is also a unidirectional transform affecting the data sent from port 2 to port 1.

### Ports

Ports are the interface between opendatacon and the outside world. A Port translates from/to the internal data structures used by opendatacon and external protocols. Current bundled port types include:

*   Null port
*   DNP3 Master and Outstation ports
*   Modbus Master and Outstation ports
*   Simulation Port
*   JSON Client and Server ports
*   Conitel Master and Outstation ports
*   MD3 Master and Outstation ports
*   File transfer port
*   Python port - **DEPRECATED**. Still supported for legacy applications, but receives only critical fixes and may be removed in a future release. Use the Lua port (below) for new work
*   Kafka producer and consumer ports; see [Event translation configuration](Code/Libs/ODC/TranslationConfig.md)
*   GoModbus client and server ports (via C API)
*   ICCP client and server ports (IEC 60870-6 TASE.2); see [ICCPPort documentation](Code/Ports/ICCPPort/README.md)
*   Lua port
    * Lua port allows custom run-time port implementations
    * See the ExampleConfig directory to see how you can write your own port in Lua
    * Lua scripts (ports, transforms, log sinks and UI command scripts) can talk to the network: TCP and TLS sockets, an HTTP(S) server and client. See [Network objects for Lua scripts](Code/Libs/LuaWrappers/README.md), and its `NetEnabled` setting for which scripts get them

Apart from custom run-time implementations in Lua, native ports can be implemented via the C API if compiling separately (and dropped into the plugin dir), or developed in-tree in C++ (compiled with opendatacon for C++ ABI compatibility). 

### Connectors

Connectors are simply a 'container' structure for logically delineating groupings of connections and transforms. They are used to add greater flexibility and permutations to how things can be configured. For example, a largely similar pattern of connections/transforms can be easily duplicated using a common connector configuration and only overriding key attributes. More on that in the details of the configuration syntax...

#### Connections

Connections simply open a bi-directional data path between two ports (or two connectors, or a port and a connector), by subscribing to both and routing data between them. A connection can also be restricted to events from particular sources.

#### Transforms

Transforms filter and transform data on entry to a Connector (ie. they're uni-directional), for a single source of data (sending port). They can be thought of as a subscription filter. For example, a transform could be implemented to add timestamps to untimestamped data, or deadband or throttle a data stream.

Custom Transforms can be implemented in Lua (see example configs in the repo). A Lua transform can use the network objects too: see [Network objects for Lua scripts](Code/Libs/LuaWrappers/README.md).

### Plugins

Plugins don't form a component of the data/event processing path. They're separate modules, listed in the main config's `Plugins`, with a `Name`, a `Type` and a `ConfFilename` (and optionally a `Library` and `ConfOverrides`), like the other components. The library is `lib<Type>`, unless `Library` is given. What it is depends on what it exports for its `Type`. A library can be more than one of these:

| Kind | Entry points (C++) | What it does |
|---|---|---|
| User interface (ConsoleUI, WebUI, LuaUICommander) | `new_<Type>Controller`, `delete_<Type>Controller` | Uses the user interface API to control the other components. |
| Translation | `init_<Type>Translation` | Adds codec types and conversions for event translation (`LuaCodecs` has the Lua codec). They're loaded before any port is built, and stay loaded. See [translation plugins](Code/Libs/ODC/TranslationConfig.md#translation-plugins). |
| Log sink | `new_<Type>Sink`, `delete_<Type>Sink` | Adds a log sink (`LuaLogging`, `TCPLogging`, `SyslogLogging`). The `ConfOverrides` (or the file) have the sink's own settings, and `LogLevel` (default `"info"`), `Format` and `UTC`. Like a sink from `add_logsink`, it starts after start-up, so it doesn't get the first messages. |

Plugins are C++ only: a C library can be a port or a connector's transform (see the [C API](#c-api-odc_c_apih)), but not a plugin.

Settings of the log sink plugins:

| Type | Settings |
|---|---|
| `LuaLogging` | `LuaFile` (a script with a `LogSink(time, logger, level, message)` function), `NetEnabled` |
| `TCPLogging` | `IP`, `Port`, `TCPClientServer` (`CLIENT` or `SERVER`) |
| `SyslogLogging` | `Host`; `Port` (514), `LocalHost` ("-"), `AppName` ("opendatacon"), `MsgCategory` ("-") |

The same sinks can be added at run time with `add_logsink <name> <level> LUA|TCP|SYSLOG ...`. The `LuaLog`, `TCPLog` and `SyslogLog` members of the main config don't exist any more: they're reported as errors and ignored.

### Extensibility

The basic components, described above, form the basis of an extensible platform.
Generally, any combination of ports can be connected together because they share the same abstract API. This also includes custom ports and transforms, so it's quite easy to create an adaptor for any of the supported protocols for your specific use case.

## Internal data structure

The internal data structures of opendatacon were adopted from the data structures in the dnp3 protocol, because this was one of the first port implementations. But it also happens to be a very comprehensive protocol, which covers a broad range of data types

*   Data is encapsulated by events
*   Events have four parts:
    *   Measurement/Payload
    *   Timestamp
    *   Index/Address
    *   Quality flags
*   Ports can send and recieve events, and use the index and type as an address to map data from/to multiple points.

## Configuration files and syntax

The included components of opendatacon use the data format [JSON](http://json.org/) (JavaScript Object Notation) for configuration. opendatacon doesn't utilise Java or JavaScript in any other capacity, but JSON was chosen for configuration because this usage matches the intention of the format:

_"JSON (JavaScript Object Notation) is a lightweight data-interchange format. It is easy for humans to read and write. It is easy for machines to parse and generate."_ - json.org

In general, the configuration of a component (port, connector, transform, connection) is contained in a JSON object. A JSON object is just a group of key value pairs, where values can be nested objects (or arrays - arrays are just lists of values). These component objects are defined within an overall JSON object. In short - a simple hierarchical configuration, explained below.

For details on JSON syntax, see the handy diagrams at [json.org](http://json.org/). When a value, string, array, object or number is referred to in the following configuration sections, it is as defined in JSON.

### Main configuration

Starting with an example configuration:

```json
{
    "LogName" :   "ODC_Log",
    "LogFileSizekB"   : 50000,
    "NumLogFiles":    1,
    "LogLevel":  "error",
     
    "Ports" :
    [
        {
            "Name" : "InPort_23",
            "Type" : "DNP3Master",
            "Library" : "DNP3Port",
            "ConfFilename" : "DMCDNP3_Master.conf",
            "ConfOverrides" : { "IP" : "192.168.5.6", "Port" : 20000, "MasterAddr" : 0, "OutstationAddr" : 1}
        },
        {
            "Name" : "OutPort_23",
            "Type" : "DNP3Outstation",
            "Library" : "DNP3Port",
            "ConfFilename" : "DMCDNP3_Outstation.conf",
            "ConfOverrides" : { "IP" : "0.0.0.0", "Port" : 20000, "MasterAddr" : 0, "OutstationAddr" : 23}
        }
    ],
    "Connectors" :
    [
        {
            "Name" : "DMC_Connector",
            "ConfFilename" : "DMCConnector.conf"
        }
    ]
}
```

The main config consists of global settings, a list of ports, a list of connectors and a list of any plugins. The global attributes are discussed in this section, and the hierarchical configuration of ports, connectors and plug-ins are discussed in following sections.

#### Keys

Here are the available keys for configuration of the main opendatacon configuration object:

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "Ports" | <span>array</span> | a list of port configurations | No, but opendatacon won't do much without any ports | Empty |
| "Connectors" | array | a list of connector configurations | <span>No, but opendatacon won't do much without any connectors</span> | <span>Empty</span> |
| "Plugins" | <span>array</span> | a list of plug-in configurations | No | <span>Empty</span> |
| "LogName" | string | filepath/name prefix for log message files. | No | "opendatacon_log" |
| "NumLogFiles" | number | A non-zero number, denoting the number of log files to be used as a 'rolling buffer' of logs. Eg. If 3 is given, files LogName0.txt, <span>LogName1.txt, <span>LogName2.txt will be written to in sequential modulo 3 order.</span></span> | No | 5 |
| "LogFileSizekB" | number | The size in kilobytes after which a log file is full, and the logging system will start a new log file. | No | 5120 |
| "LogLevel" | string | "trace", "debug", "info", "warning", "error", "critical" or "off" | No | "info" |
| "ConsoleLevel" | string | Console sink log level. Same values as LogLevel. | No | "error" |

### Port configuration

#### Keys

Here are the available keys for configuration of a port in opendatacon. An object with these keys is used as a member of the "Ports" list in the main configuration.


| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "Name" | string | The name of the port. This needs to be a unique identifier. | Yes | N/A |
| "Type" | string | This defines the specific implementation of a port. There is an inbuilt port implementation called "Null" (which throws away data - for testing), but otherwise, ports are implemented in libraries, and this is used to find the port construction routine in the library. See "Library" below for how the library itself is found. | Yes | N/A |
| "ConfFilename" | string | The filepath/name to a file containing the implementation specific configuration for the port. This is discussed separately for the included port types in following sections. | Yes | N/A |
| "ConfOverrides" | object | Implementation specific configuration, in the main configuration itself. It is applied after the "ConfFilename" file, so it adds to or overrides it. Like a config file, it can have an "Inherits" list of files, which are applied before the rest of the object (and after the "ConfFilename" file and the files that it inherits). | No | Empty |
| "Library" | string | The base name of the library containing the port implementation. This is required if the library contains multiple port implementations, and hence can't be derived from the port type. Eg. The DNP3 port library contains the port implementations DNP3Outstation and DNP3Master, but the library base name is "DNP3Port" (which resolves to libDNP3Port.so/dylib under POSIX and DNP3Port.dll under windows). By default the library base name is assumed to be "Type"Port. | No | Derived from "Type" |

### Connector configuration

#### Keys

Here are the available keys for configuration of a connector in opendatacon. An object with these keys is used as a member of the "Connectors" list in the main configuration.

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "Name" | string | The name of the connector. <span>This needs to be a unique identifier.</span> | Yes | N/A |
| "ConfFilename" | string | <span>The filepath/name to a file containing the JSON object for configuring the connections and transforms belonging to a connector.</span> | Yes | N/A |

Here is an example of the object in the file referred to by "ConfFilename":

```json
{
	"Connections" :
	[
		{
			"Name" : "Test JSON to DNP3",
			"Port1" : "Test JSON input",
			"Port2" : "Test DNP3 Outstation"
		},
		{
			"Name" : "Test DNP3 to Null",
			"Port1" : "Test DNP3 Master",
			"Port2" : "Test DNP3 Outstation"
		}
	],


	"Transforms" :
	[
		{
			"Type" : "IndexOffset",
			"Sender": "Test JSON input",
			"Parameters" : {
				"Offset" : 1
			}
		}
	]
}
```

#### Config file keys

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "Connections"| array | list of connection configurations for the connector | No, but the connector won't do anything without any connections | Empty |
|"Transforms" | array | list of transform configurations for the connector | No | Empty |

### Connection configuration

#### Keys

Here are the available keys for configuration of a connection in opendatacon. An object with these keys is used as a member of the "Connections" list in the connector config file.

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "Name" | string | <span>The name of the connection. This needs to be a unique identifier.</span> | Yes | N/A |
| "Port1" and <span>"Port2"</span> | string | The names of the ports (or connectors - see below) that the connection routes between. Notice that there isn't a 'from' or 'to' port, because a connection is bidirectional. | Yes | N/A |
| "EventSourceRestriction" | string or array of strings | Restricts the events routed over this connection to those whose `SourcePort` (evaluated after any transforms) matches one of the given values. Events originating from Port1 or Port2 themselves always pass, including connection state events. If omitted, all events are routed. See below. | No | Not restricted |

#### Routing one port's events to many ports by source

A single port that produces events for many devices (for example a Kafka consumer) can be connected to a separate port per device, within one connector. Each connection uses "EventSourceRestriction" to select the events for its device by `SourcePort`, which the producing port must set per device.

```json
{
	"Connections" :
	[
		{ "Name" : "devA", "Port1" : "Kafka", "Port2" : "DNP3_A", "EventSourceRestriction" : ["deviceA"] },
		{ "Name" : "devB", "Port1" : "Kafka", "Port2" : "DNP3_B", "EventSourceRestriction" : "deviceB" }
	]
}
```

Notes:
* The restriction applies in both directions, with one list. For events sent by a port, a `SourcePort` equal to that port's own name always matches. So in the example, events from `DNP3_A` with `SourcePort` of `DNP3_A` or `deviceA` reach `Kafka`, but events with any other `SourcePort` do not.
* Because events from a port with its own name as `SourcePort` reach every restricted connection of that port, a producer that leaves `SourcePort` unassigned will send those events to all of them. The Kafka consumer port sets an empty `SourcePort` to its own name.
* The restriction is evaluated after the sender's transforms, so a transform that changes `SourcePort` changes the routing. Transforms are per sender, not per connection.
* An event that matches no connection is dropped and the status callback is called with `UNDEFINED`.
* If the same two ports also have an unrestricted connection, the unrestricted connection takes precedence: events are delivered once.

#### Connecting connectors to each other

"Port1" and "Port2" can also name another connector, so connectors can be composed. For example, a fan-out connector can route by `SourcePort` to a connector per device, and each device connector can have its own transforms:

```
Kafka <-> Fanout <-> DevA [IndexOffset] <-> DNP3_A
                 <-> DevB [IndexOffset] <-> DNP3_B
```

```json
{ "Name" : "Fanout", "Connections" : [
	{ "Name" : "toA", "Port1" : "Kafka", "Port2" : "DevA", "EventSourceRestriction" : ["deviceA", "DNP3_A"] },
	{ "Name" : "toB", "Port1" : "Kafka", "Port2" : "DevB", "EventSourceRestriction" : ["deviceB", "DNP3_B"] } ] }
{ "Name" : "DevA", "Connections" : [ { "Name" : "A", "Port1" : "Fanout", "Port2" : "DNP3_A" } ],
	"Transforms" : [ { "Type" : "IndexOffset", "Sender" : "Fanout", "Parameters" : { "Offset" : 100 } } ] }
```

Notes:
* A connector sees the connector that sent an event as the event's sender, so its connections and transforms refer to that connector by name (`"Sender" : "Fanout"` above).
* The implied `EventSourceRestriction` rule applies at each connector. Events coming back from `DNP3_A` reach `Fanout` from sender `DevA`, but keep their `SourcePort` of `DNP3_A`. So `DNP3_A` has to be listed in the restriction on the `Fanout` connection, as in the example.
* Connection state is aggregated across connectors: a port is only told that it is no longer in demand when nothing upstream, through any connector, is still connected.
* Connectors are connected after all of them have been created, so they can refer to each other in any order. Loops of connectors aren't detected: if a loop is intended, the transforms in it have to make sure events eventually stop.

### Transform configuration

#### Keys

Here are the available keys for configuration of a transform in opendatacon. An object with these keys is used as a member of the "Transforms" list in the connector config file.

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "Type" | string | This defines the specific transform implementation to use. Built-in transform types are "IndexOffset", "IndexMap", "Threshold", "Rand", "RateLimit", "LogicInv", "BlackHole", and "AnalogScaling". Additional transform types can be loaded from shared libraries. | Yes | N/A |
| "Sender" | string or array of strings | This should be set to the name of the port (or connector) that the transform applies to, or a list of them. Any connections in the same connector as the transform, will route data from the specified sender to the transform before routing to the opposite port. Anything other than strings is an error, and the transform is skipped. | Yes | N/A |
| "Parameters" | value | JSON value to pass to the transform for implementation specific configuration. |
| "Library" | string | The base name of the library containing the <span>transform</span> implementation. This is required if the library contains multiple <span>transform</span> implementations, and hence can't be derived from the <span>transform</span> type. Eg. By default the library base name is assumed to be "Type"Transform. | No | Derived from "Type" |


##### IndexOffset "Parameters"

The IndexOffset transform expects a JSON object with the following keys to be provided as the "Parameters" value:

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "Offset" | number | An integer to add to the point index of a data event. Note this can be negative, but the resulting index should be designed to be unsigned. | No | 0 |


##### Threshold "Parameters"

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "threshold_point_index" | number | The index of the Analog point to be used as the value to threshold gate a group of points | No | 0 |
| "threshold" | number | The value which the Analog value has to meet or surpass to allow data past for the group of points | No | approx -1.79769313486231570815e+308 |
| "points" | <span>array</span> | The point indexes of the points that should be blocked if the Analog value doesn't meet the threshold | No | Empty |

##### IndexMap "Parameters"

The IndexMap transform enables point indexes to be remapped. It expects a JSON object with the following keys to be provided as the "Parameters" value:

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "AnalogMap" | JSON object | A JSON object containing two arrays. | No | Empty |
| "BinaryMap" | JSON object | A JSON object containing two arrays. | No | Empty |
| "ControlMap" | JSON object | A JSON object containing two arrays. | No | Empty |

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| "From" | array | An array containing the point indicies from the sending port. | No | Empty |
| "To" | array | An array containing the new point indicies. These are sequential - From[n] will be changed to To[n], where n is the index of the array. | No | Empty |

The below example maps analog point 100-105 to 0-5 (e.g. index 100 becomes index 0)
```json
{
    "Type" : "IndexMap",
    "Sender": "DNP3Master",
    "Parameters" :
    {
        "AnalogMap" :
        {
            "From":
            [100,101,102,103,104,105],
            "To":
            [0,1,2,3,4,5]
        }
    }
}
```
##### Rand "Parameters"

There are no expected parameters for the Rand transform. Any given will be ignored.

## Extensions

If the inbuilt types, and bundled extensions don't meet your needs, then you opt to use a custom Port, Transform, Log sink, or UI script to do what you want. Each of these base components has an implementation to let you load a Lua script to do what you want. See the examples:
```
ExampleConfig/SelfDocumentingLuaPort/
```
```
ExampleConfig/LuaTransform_n_CommandScript/
```
Each kind of Lua script can also talk to the network (TCP, TLS, HTTP and HTTPS), as its `NetEnabled` setting allows: see [Network objects for Lua scripts](Code/Libs/LuaWrappers/README.md).

### Transform UI queries

The `DataConnectors` responder offers `TransformList`, `TransformConfiguration`, `TransformCurrentState`, `TransformStatistics`, and `TransformStatus`. Select the connector as the usual target, then supply the transform name as the next positional argument. For example:

```
DataConnectors TransformList MyConnector
DataConnectors TransformCurrentState MyConnector MyTransform
DataConnectors TransformStatus MyConnector MyTransform
DataConnectors TransformConfiguration MyConnector #0
```

The list is in configuration order and includes each instantiated transform's name, type, sender(s), and zero-based index in the connector's `Transforms` array. A transform shared by multiple senders appears once. If names repeat within a connector, use `#<index>`; names need not be unique across connectors. Encode `#` as `%23` in a URL. Named API parameters can instead use `Target` and `Transform`, or `Target` and `TransformIndex` (a decimal index without `#`). `TransformConfiguration` includes the configured entry and the transform's parameters. State, statistics, and status are JSON null when not provided by a transform. C++ transform authors can override the corresponding getters; they must make their results safe to read concurrently with event processing.

A LuaTransform can provide current state for these queries by defining `GetCurrentState()`:

```lua
local count = 0
function Event(event, allow)
    count = count + 1
    allow(event)
end
function GetCurrentState()
    return { events = count, status = "running" }
end
function GetStatistics()
    return { events = count }
end
function GetStatus()
    return { status = "running" }
end
```

The host calls `GetCurrentState()`, `GetStatistics()`, and `GetStatus()` on the transform's Lua strand. Each function is optional; if it is missing or errors, its query returns JSON null. A queued call that doesn't finish within 100 ms also returns null, although a call dispatched inline can take longer. Return values use the same Lua-to-JSON conversions as `odc.EncodeJSON`: for example, `"Json::nullValue"` represents JSON null, `nil` becomes the string `"LUA_TNIL"`, and unsupported Lua values are represented by descriptive strings. Mixed or sparse tables become objects; empty tables are objects. Table nesting is limited to 128 levels by default; deeper tables, including cycles, are replaced with the string `"ERROR_MAX_DEPTH"`.

`odc.EncodeJSON(value, maxDepth)` also accepts an optional non-negative integer depth limit. The root table counts as level 1; with a limit of 0, even the root table is pruned. Invalid limits use the default of 128. Publish only information intended for UI consumers; configuration and state may be visible through enabled UIs.

Changing the C++ `Transform` base class changes its ABI: rebuild externally compiled C++ transform libraries against the updated headers. C API transforms do not need a new C API to use the default queries.

### DNP3 Port Library

#### Features

#### Configuration

A DNP3 port is configured by setting the "Type" of a port to either "DNP3Master" or "DNP3Outstation", the "Library" to "DNP3Port", and the "ConfFilename" to a file containing the JSON object discussed below.

##### Common keys to DNP3 Master and Outstation

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| IP | IP address | IP address of the server if in client mode (see TCPClientServer). IP address of interface to listen on if in server mode. | No | Client: 127.0.0.1, Server: 0.0.0.0 |
| Port | number | Port number to communicate on. | No | 20000 |
| MasterAddr | number | Master station address | No | 0 |
| OutstationAddr | number | Outstation address | No | 1 |
| LinkTimeoutms | number | Connection timeout in milliseconds | No | 1000 |
| LinkKeepAlivems | number | Time to keep the connection alive for in milliseconds. | No | 10000 |
| EnableUnsol | boolean | Enable unsolicited events | No | true |
| UnsolClass1 | boolean | Enable Class 1 unsolicited events | No | false |
| UnsolClass2 | boolean | Enable Class 2 unsolicited events | No | false |
| UnsolClass3 | boolean | Enable Class 3 unsolicited events | No | false |
| Analogs | JSON object | List of indvidual index objects, or a range object containing a start and a stop value. | No | empty |
| Binaries | JSON object | List of indvidual index objects, or a range object containing a start and a stop value. | No | empty |
| BinaryControls | JSON object | List of indvidual index objects, or a range object containing a start and a stop value. | No | empty |
| TCPClientServer | string | Return one of CLIENT, SERVER, DEFAULT. | No | CLIENT |
| ServerType | string | Connection type - ONDEMAND, PERSISTENT, MANUAL. | No | ONDEMAND |
| TimestampOverride | enum | Override the timestamp received - ALWAYS, ZERO, NEVER. When configured to ZERO the timestamp will only be overwritten if the received time == 0. | No | ZERO |

##### DNP3 Master

###### Example
```json
{
    //------- DNP3 Link Configuration--------#
    "IP" : "1.2.3.4",
    "Port" : 20000,
    "MasterAddr" : 0,
    "OutstationAddr" : 1,
    "LinkTimeoutms" : 1000,
     
    //-------- DNP3 Common Application Configuration -------------#
    "EnableUnsol": true,
    "UnsolClass1": true,
    "UnsolClass2": true,
    "UnsolClass3": true,
    //-------Master Stack conf--------#
    "MasterResponseTimeoutms" : 30000,
    "MasterRespondTimeSync" : true,
    "DisableUnsolOnStartup" : true,
    "StartupIntegrityClass0" : true,
    "StartupIntegrityClass1" : true,
    "StartupIntegrityClass2" : true,
    "StartupIntegrityClass3" : true,
    "IntegrityOnEventOverflowIIN" : true,
    "TaskRetryPeriodms" : 30000,
    "IntegrityScanRatems" : 3600000,
    "EventClass1ScanRatems" : 0,
    "EventClass2ScanRatems" : 0,
    "EventClass3ScanRatems" : 0,
    "OverrideControlCode" : "PULSE",
    "DoAssignClassOnStartup" : false,
     
    //-------Point conf--------#
    "Binaries" : [{"Index": 5}],
    "Analogs" : [{"Range" : {"Start" : 0, "Stop" : 5}}],
    "CommsPoint" : {"Index" : 0, "FailValue" : true}
    //"BinaryControls" : [{"Range" : {"Start" : 0, "Stop" : 5}}],  
}
```

###### Config file keys

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| MasterResponseTimeoutms | number | Application layer response timeout. | No | 5000 |
| MasterRespondTimeSync | boolean | If true, the master will do time syncs when it sees the time IIN bit from the outstation. | No | true |
| DisableUnsolOnStartup | boolean | If true, the master will disable unsol on startup (warning: setting false produces non-compliant behaviour) | No | true |
| StartupIntegrityClass0 | boolean | If true, the master will perform a Class 0 scan on startup. | No | true |
| StartupIntegrityClass1 | boolean | If true, the master will perform a Class 1 scan on startup. | No | true |
| StartupIntegrityClass2 | boolean | If true, the master will perform a Class 2 scan on startup. | No | true |
| StartupIntegrityClass3 | boolean | If true, the master will perform a Class 3 scan on startup. | No | true |
| IntegrityOnEventOverflowIIN | boolean | Defines whether an integrity scan will be performed when the EventBufferOverflow IIN is detected. | No | true |
| TaskRetryPeriodms | number | Time delay beforce retrying a failed task. | No | 5000 |
| IntegrityScanRatems | number | Frequency of Class 0 (integrity) scan. | No | 3600000 |
| EventClass1ScanRatems | number | Frequency of Class 1 scan. | No | 1000 |
| EventClass2ScanRatems | number | Frequency of Class 2 scan. | No | 1000 |
| EventClass3ScanRatems | number | Frequency of Class 3 scan. | No | 1000 |
| DoAssignClassOnStartup | boolean | If true, the master performs an AssignClass task on startup. | No | false
| OverrideControlCode | opendnp3 ControlCode | Overrides the control code sent by an upstream master station. | No | Undefined
| CommsPoint | JSON object | JSON object containing the point index and fail value | No | empty
| MaxCommandBatchCount | number | Maximum number of commands sent in one direct operate request. Batching is enabled when this and MaxCommandBatchPeriodms are both non-zero. Saves round trips when commands arrive in bursts on high latency links. A batch only holds one command type and one command per point, so a type change or a repeated point sends the batch early. A warning is logged at startup if this is more than fit in MaxTxFragSize, or more than MaxControlsPerRequest (set that to the outstation's limit). | No | 0 |
| MaxCommandBatchPeriodms | number | Maximum time commands are held to batch them. The actual hold time adapts to the command arrival rate, so isolated commands aren't delayed. | No | 0 |
| CommandBatchResponseWeight | number (0.0 - 1.0) | Smoothing weight for the arrival rate used to adapt the batch period. Higher reacts faster. | No | 0.1 |


##### DNP3 Outstation

###### Example

```json
{
    //------- DNP3 Link Configuration--------#
    "IP" : 0.0.0.0,
    "Port" : 20000,
    "MasterAddr" : 0,
    "OutstationAddr" : 1,
    "LinkTimeoutms" : 1000,
     
    //-------- DNP3 Common Application Configuration -------------#
    "EnableUnsol": true,
    "UnsolClass1": false,
    "UnsolClass2": false,
    "UnsolClass3": false,
     
    //-------Outstation Stack conf--------#
    "SelectTimeoutms" : 30000,
    "SolConfirmTimeoutms" : 30000,
    "UnsolConfirmTimeoutms" : 30000,
    "EventBinaryResponse": "Group2Var2",
    "EventAnalogResponse": "Group32Var5",
    "EventCounterResponse": "Group22Var1",
    "StaticBinaryResponse": "Group1Var2",
    "StaticAnalogResponse": "Group30Var5",
    "StaticCounterResponse": "Group20Var1",

    "WaitForCommandResponses": false,
    //-------Point conf--------#
    "Binaries" : [{"Index": 0},{"Index": 5}],
    "Analogs" : [{"Range" : {"Start" : 0, "Stop" : 5}}]
//"BinaryControls" : [{"Range" : {"Start" : 0, "Stop" : 5}}]
     
}
```

###### Config file keys

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| MaxControlsPerRequest | number | The maximum number of controls the outstation will attempt to process from a single APDU. | No | 16 |
| MaxTxFragSize | number (kB) | The maximum fragment size the outstation will use for fragments it sends. | No | 2048 |
| SelectTimeoutms | number | How long the outstation will allow an operate to proceed after a prior select. | No | 10000 |
| SolConfirmTimeoutms | number | Timeout for solicited confirms. | No | 5000 |
| UnsolConfirmTimeoutms | number | Timeout for unsolicited confirms. | No | 5000 |
| WaitForCommandResponses | boolean | When responding to a command, wait for downstream command responses, otherwise returns success. | No | false |
| StaticBinaryResponse | DNP3 data type | Group and variation for static binary data | No | Group1Var1 |
| StaticAnalogResponse | DNP3 data type | Group and variation for static analog data | No | Group30Var5 |
| StaticCounterResponse | DNP3 data type | Group and variation for static counter data | No | Group20Var1 |
| EventBinaryResponse | DNP3 data type | Group and variation for event binary data | No | Group2Var1 |
| EventAnalogResponse | DNP3 data type | Group and variation for event analog data | No | Group32Var5 |
| EventCounterResponse | DNP3 data type | Group and variation for event counter data | No | Group22Var1 |
| MaxBinaryEvents | number | The number of binary events the outstation will buffer before overflowing. | No | 1000 |
| MaxAnalogEvents | number | The number of analog events the outstation will buffer before overflowing. | No | 1000 |
| MaxCounterEvents | number | The number of counter events the outstation will buffer before overflowing. | No | 1000 |

### Modbus Port Library
```
See ExampleConfig/Modbus-test/ and ExampleConfig/EverythingInOne/ for practical ModbusMaster/ModbusOutstation examples.
```

### Simulation Port Library
#### Features
#### Configuration
##### Example
```JSON
{
    //-------Point conf--------#
    "Binaries" : 
    [
        {"Index": 0},{"Index": 1},{"Index": 5},{"Index": 6}
    ],

    "Analogs" : 
    [
        {"Range" : {"Start" : 0, "Stop" : 2}, "StartVal" : 50, "UpdateIntervalms" : 0, "StdDev" : 2},
        {"Range" : {"Start" : 3, "Stop" : 5}, "StartVal" : 230, "UpdateIntervalms" : 0, "StdDev" : 5}
    ],

    "BinaryControls" : 
    [
        {"Index" : 0, "FeedbackBinaries" : [{"Index" : 0, "FeedbackMode" : "PULSE"}]}
    ]
}
```
##### Root level keys
| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| Analogs | JSON object | List of items from the analog keys table. | No | empty |
| Binaries | JSON object | List of items from the binary keys table. | No | empty |
| BinaryControls | JSON object | List of items from the binary control keys table. | No | empty |
| AnalogControls | JSON object | List of items from the analog control keys table. | No | empty |

##### Analog Keys
| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| Index | number | The point index. | Must include a point or a range. | Empty |
| Range | JSON object | The start and stop point indexes (number). E.g. {"Start" : 0, "Stop" : 5} | Must include a point or a range. | Empty |
| StdDev | number | The standard deviation from the mean (StartVal). Used each time the point updates. | No | Empty |
| UpdateIntervalms | number | How often the point will update. | No | Empty |
| StartVal | number | The start value and mean from which each subsequent point update is calculated. | No | Empty |

##### Binary Keys
| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| Index | number | The point index. | Must include a point or a range. | Empty |
| Range | JSON object | The start and stop point indexes (number). E.g. {"Start" : 0, "Stop" : 5} | Must include a point or a range. | Empty |
| UpdateIntervalms | number | How often the point will update. | No | Empty |
| StartVal | boolean ( 0 \| 1 ) | The binary start value. | No | Empty |

##### Binary Control Keys
| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| Index | number | The point index. | Must include a point or a range. | Empty |
| Range | JSON object | The start and stop point indexes (number). E.g. {"Start" : 0, "Stop" : 5} | Must include a point or a range. | Empty |
| Intervalms | number | The duration for which a pulse is applied. | No | Empty |
| FeedbackBinaries | JSON object | JSON object containing the fields in the next table. | No | Empty |

###### Feedback Binary Keys
| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| Index | number | The point index. | Yes | Empty |
| OnValue | boolean ( 0 \| 1 ) |  |  | Empty |
| OffValue | boolean ( 0 \| 1 ) |  |  | Empty |
| Feedback Mode | number | Feedback mode can be PULSE or LATCH. | No | LATCH |

##### Analog Control Keys
Accepts `AnalogOutputInt16`, `AnalogOutputInt32`, `AnalogOutputFloat32` and `AnalogOutputDouble64` events for a configured index (anything else gets `NOT_SUPPORTED`). A control with neither key below just succeeds.

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
| Index | number | The control index. | Yes | Empty |
| FeedbackAnalogs | array of numbers | Configured analog indexes (they must be in Analogs): each takes the commanded value and publishes it. The control is `BLOCKED`, changing nothing, while any of them is forced. An analog that also updates itself carries on from the new value. | No | Empty |
| PublishStatusEvent | boolean | Also publish the commanded value as an `AnalogOutputStatus` event with the control's own index. | No | false |

### JSON Port Library

#### Features

#### Configuration

A JSON port is configured by setting the "Type" of a port to "JSONClient" or "JSONServer", the "Library" to "JSONPort", and the "ConfFilename" to a file containing the JSON object discussed below.

##### JSON Client

###### Example

```json
{
    "JSONPointConf" :
    [
    {
        // The type of points - Analog or Binary
        "PointType" : "Analog",
        "Points" :
        [
            {
              "Index" : 0,
              "StartVal" : 3.46,
              "JSONPath" : ["Weather Data","Wind Speed"]
            },
            {
              "JSONPath" : ["Weather Data","Humidity"],
              "Index" : 1
            }
        ]
    },
 
    {
        "PointType" : "Binary",
        "Points" :
        [
            {
              "Index" : 0,
              "JSONPath" : ["Device","Status"],
              "TrueVal" : "GOOD",
              "StartVal" : "GOOD"
            },
            {
              "JSONPath" : ["Device","Online"],
              "Index" : 1,
              "TrueVal" : "YES",
              "FalseVal" : "NO",
              "StartVal" : "SOMETHING ELSE" //true and false are both defined - another state will produce bad quality
            }
        ]
    }
    ]
}
```

###### Config file keys

| Key | Value Type | Description | Mandatory | Default Value |
|-----|------------|-------------|-----------|---------------|
|JSONPointConf | array | A list of objects containing point configuration for a type of points. | No - but the port won't do anything without some point configurations | Empty |
|JSONPointConf[]:PointType | string | A string denoting which type of internal events the points in this JSONPointConf member are converted to. Supported values are "Analog", "Binary", "OctetString", "Control", and "AnalogControl". | Yes | N/A |
|JSONPointConf[]:Points | array | A list of objects containing the configuration for each of the points in this <span style="line-height: 1.4285715;">JSONPointConf member.</span> | No - but there's no reason to have a <span style="line-height: 1.4285715;">JSONPointConf object with no points</span> | Empty |
|JSONPointConf[]:Points[]:JSONPath | array | The JSON Path (sequence of nested keys) as an array of strings, to map to a point | No - but the point will never update | Empty |
|JSONPointConf[]:Points[]:Index | number | <span>The index of the point to map to</span> | Yes | N/A |
|JSONPointConf[]:Points[]:StartVal | value | An optional value to initialise the point | No | undefined |
|JSONPointConf[]:Points[]:TrueVal | value | For "Binary" <span style="line-height: 1.4285715;">PointType, the value which will parse as true</span> | Yes/No - see default | At least one of TrueVal and FalseVal needs to be defined. If only one is defined, any value other than that will parse to be the opposite state. If both are defined, any value other than those will parse to force the point bad quality (but not change state). |
|JSONPointConf[]:Points[]:FalseVal | value | <span>For "Binary"</span> <span>PointType, the value which will parse as false</span> | <span>Yes/No - see default</span> |

#### Elasticsearch

It is possible to historise data from opendatacon by simply pointing a JSON port at Logstash and Elastic search.

A basic configuration of the logstash.conf

```
input {
  tcp {
    port => 2598
    codec => json
    mode => client
    host => "127.0.0.1"
    type => "opendatacon"
  }
}
output {
  elasticsearch {
    hosts => ["localhost:9200"]
    sniffing => true
    manage_template => false
    index => "opendatacon-"
    document_type => "%{[@metadata][type]}"
  }
}
```

### Null Port Library
The null port is equivalent of /dev/null as a DataPort and can be used for testing purposes. There is no configuration data required. 

The null port is simply created as follows:
```JSON
{
	"Name" : "Null",
	"Type" : "Null",
	"ConfFilename" : "/dev/null"
}
```

## Datetime helpers

Timestamps are unsigned Unix epoch milliseconds. Existing C++ calls and Lua calls without an options table use local time and the format `%Y-%m-%d %H:%M:%S.%e`, where `%e` means milliseconds.

Lua accepts an optional third boolean: `true` selects UTC; omitted or `false` selects local time.

New C++ `DateTimeOptions`, Lua options tables and C API `C_DateTimeOptions` default to UTC and RFC 3339, for example `2026-07-15T12:34:56.123+00:00`. The default parser also accepts `Z`. When parsing a chrono pattern, `%S` and `%T` accept no fractional seconds or up to nine digits of them, truncated (not rounded) to milliseconds.

Custom chrono patterns include `%F` (date), `%T` (time), `%z`/`%Ez` (offset) and `%Z` (abbreviation); in chrono patterns `%e` is the day of the month. See the [chrono format reference](https://en.cppreference.com/w/cpp/chrono/parse) for additional directives.

Options specify `zone` (`UTC`, `local`, an IANA name or a fixed offset such as `+05:45`), `format`, `style` (`chrono` or `legacy`) and `ambiguous` (`reject`, `earliest` or `latest`).

`DateTimeOptions` is configured per port. To share the same settings across ports, put them in a common file and reference it through each port config's existing `Inherits` list (in the port's config file, or in its "ConfOverrides"):

`shared-datetime.json`:

```json
{ "DateTimeOptions": { "Zone": "Australia/Sydney" } }
```

A port config that reuses it:

```json
{ "Inherits": ["shared-datetime.json"] }
```

Per-port options are used for `GetCurrentState()` timestamps in DNP3, JSON, ICCP and SimPort, and GoModbusServer state snapshots; FileTransfer filename and persisted file-modification timestamps; and Kafka translation timestamps. If a port config also defines `DateTimeOptions`, that port's object takes precedence over the inherited object. FileTransfer `Filename.Date.Format` behavior remains available when no applicable `DateTimeOptions` is configured. Translation (Kafka) timestamps are RFC 3339 in UTC unless `DateTimeOptions` says otherwise. For everything else, if no options are configured, legacy behavior is unchanged. There is no dataconcentrator-wide datetime default.

Log timestamps are configured separately with each sink's `UTC`/`LOCAL` selector (`LogUTC` and `ConsoleUTC` for the built-in file and console sinks); defaults remain host-local time. Log `Format` remains a spdlog pattern, not a `DateTimeOptions.Format` pattern.

Numeric offsets in input determine the instant; an explicitly selected zone must agree. Nonexistent local times, unresolved ambiguous times, invalid dates and negative epoch results are rejected.

Local time resolution and named zones depend on the host's timezone data. The local zone is the system zone; process-level `TZ` overrides are not guaranteed to be honored. Parsing and formatting use `date.h`; Unix uses system zoneinfo and Windows uses native timezone rules.

```lua
local text = odc.msSinceEpochToDateTime(ms, {zone = "Australia/Sydney"})
local ms = odc.msSinceEpoch(text, {zone = "Australia/Sydney"})
local utc = odc.msSinceEpochToDateTime(ms, nil, true)
```

Lua returns `nil` on errors. The C API `ms_since_epoch_to_datetime` and `datetime_to_ms_since_epoch` return 0 on success and -1 on failure. Initialize options with `C_DATETIME_OPTIONS_INIT`; NULL options select the defaults.

## C++ API

### Port

Custom implementations of ports are supported by allowing dynamic libraries to be loaded at runtime. See the port configuration section of this document for how to configure the loading.

To be successfully loaded, a library only needs to export a single C style construction routine for each type of port it implements, of the form:

```c
extern "C" DataPort* new_PORTNAMEPort(const std::string& aName, const std::string& aConfFilename, const Json::Value& aConfOverrides);
extern "C" void delete_PORTNAMEPort(DataPort*);
```

PORTNAME in the example above is the name used as "Type" in the port configuration. It must return a pointer to a new heap allocated instance of a descendant of C++ class DataPort. The declaration of DataPort is included here for context. The whole class hierarchy for DataPort from the public header files (include directory in the opendatacon repository) is needed in practice.

```C++
See include/opendatacon/DataPort.h 
```
If you're not keen to write and build a DataPort in C++, check out LuaPort, which allows you to load a Lua script as a port implementation.

### Transform

Similar to Ports, custom Transforms can be implemented as dynamically loaded modules with specified entry points.

```c
extern "C" Transform* new_SOMETransform(const Json::Value& params);
extern "C" void delete_SOMETransform(Transform* pSometx);
```
The 'newing' function just has to construct a instance of a class derriving from the Transform base class (see below) on the heap, and return a pointer to the object.

The 'deleting' function just has to destroy the specified object.

```C++
See include/opendatacon/Transform.h 
```

### User interface

```C++
See include/opendatacon/IUI.h 
```

## C API (`odc_c_api.h`)

opendatacon provides a pure C API (`include/opendatacon/odc_c_api.h`) that lets you write port and transform modules as ordinary C shared libraries — no C++ inheritance or complex build setup required.

A C module is a shared library that exports a fixed set of `odc_*` symbols. The C++ framework (`C_Port` and `C_Transform` wrappers in the `CAPI` library) loads the library, resolves the symbols, and bridges between the C functions and the opendatacon event system.

### Version symbol

opendatacon detects a library as using the C API if it exports an appropiate version function:
```c
// Function to querie the C API version targeted by the library.
const char* odc_c_api_version(void);
```
It should simply return the version defined in the API header (ODC_C_API_VERSION):
```c
// All modules targeting the opendatacon C API should implement this:
const char* odc_c_api_version(void)
{
    return ODC_C_API_VERSION;
}
```

This is the **C API ABI version**, not the module's release version. A module may optionally export `odc_module_version()` to have its release version included in the `version` UI command:
```c
// Optional; omit this symbol to report the module release version as "unknown".
const char* odc_module_version(void)
{
    return "2.4.1";
}
```
The returned release-version string must remain valid while the library is loaded. The `version` command returns `CAPIModules` as an object mapping each configured library name to its release version. Multiple instances using the same library name appear once. Libraries without the optional symbol remain supported and report `"unknown"`.

### Module kinds

Every kind is `odc_<kind>_<verb>`, and its `create` has the same shape: `(type, name, config_json)`. `type` is the `Type` of the config entry (a library can handle more than one), `name` is the unique name, and `config_json` is the resolved config as JSON (the `ConfFilename` file with the `ConfOverrides` over it; for a transform, its `Parameters`). They're borrowed: copy what you need.

`create` returns the **instance**: your own per-instance state, as an opaque pointer. The other functions are passed it back as `inst`, and so are the host's functions. It has to be unique, and not `NULL` (that's an error, and nothing is made). The host's functions for an instance work once `create` has returned.

```c
// Port: a "Ports" entry
void* odc_port_create(const char* type, const char* name, const char* config_json);
void  odc_port_destroy(void* inst);
void  odc_port_build(void* inst);
void  odc_port_enable(void* inst);
void  odc_port_disable(void* inst);
void  odc_port_event(void* inst, const struct C_EventInfo* event, const char* sender, C_StatusCallback* cb);

// optional: JSON strings (malloc'd), and the function that frees them
const char* odc_port_stats_json(void* inst);
const char* odc_port_state_json(void* inst);
const char* odc_port_status_json(void* inst);
void        odc_port_free_string(const char* str);

// Transform: a "Transforms" entry of a connector
void* odc_transform_create(const char* type, const char* name, const char* config_json);
void  odc_transform_destroy(void* inst);
void  odc_transform_enable(void* inst);
void  odc_transform_disable(void* inst);
void  odc_transform_event(void* inst, const struct C_EventInfo* event, C_PassCallback* cb);
```

* A port gets events in `odc_port_event()`, and has to respond with the host's `invoke_status_callback(&cb, status)` exactly once. It publishes with `publish_event`.
* A transform gets a pass callback handle with each event, and has to invoke it exactly once, with the host's `invoke_pass_callback(&cb, event)`: with the (possibly modified) event to pass it on, or `NULL` to drop it. Like a port's status callback (and the C++ `Event()`'s allow callback, and the Lua transform's second argument) it can be invoked later, from any thread.

### Host API (calling opendatacon from C code)

A library doesn't link against opendatacon. It exports `odc_library_init()`, which the host calls once after loading it, with a table of function pointers (`struct C_ODC_HostAPI`) to keep and call through:

```c
static const struct C_ODC_HostAPI* odc = NULL;
void odc_library_init(struct C_ODC_HostAPI* odc_host_api) { odc = odc_host_api; }

// eg. in odc_port_event():
odc->invoke_status_callback(&cb, C_CommandStatus_SUCCESS);
```

The table has, among others:

* Events (ports): `invoke_status_callback` (respond to `odc_port_event`, exactly once), `publish_event`, `publish_connect_state`, `in_demand`.
* Ports and transforms: `get_config_json` (the config that `create` was given), `log` and `should_log`, with the levels `C_LogLevel_Trace` (0) to `C_LogLevel_Off` (6), and timers. Transforms: `invoke_pass_callback`. The `odc_LogInfo(inst, msg)` and similar macros call `odc->log`, so they need the table to be called `odc`.
* Timers (ports and transforms): `ms_timer_callback`, `ms_repeating_callback` and `cancel_timer`, in order with the instance's other calls.
* Utilities: dates and times with `C_DateTimeOptions` (`ms_since_epoch`, `ms_since_epoch_to_datetime`, `datetime_to_ms_since_epoch`), hex, paths, processes, and names of enumerated values.
* Event translation, the same engine as the KafkaPort's: a port whose config has a `PointTranslationMap` or `DefaultPayloadCodec` (`"builtin:default-template"` for the default format with no point map) (a [translation config](Code/Libs/ODC/TranslationConfig.md)) has an engine, which the host builds (before `odc_port_build()`), drains on disable and destroys. The library calls `translation_serialise` and `translation_deserialise` (keyed by its `inst`), `translation_flush`, `translation_is_mapped`, and `translation_channel_count` and `translation_channel` (the topics to subscribe to). It gets the results in `odc_port_serialised()` (a message to send) and `odc_port_deserialised()` (events to publish), and optionally `odc_port_translation_error()`. The exports it has say which way: serialised for events to messages, deserialised for messages to events, or both.
* Every call into the library (the exports, timers, and the callbacks of published events) is made on the instance's strand: one at a time, in order.

Structs don't change within a major version: a minor version adds host functions (at the end of the table), or optional functions for a library to export. `C_EVENT_INFO_INIT` zeroes an event. Enumerators are `C_<Enum>_<Value>`, and an enumerated value has the type of its C++ enum (`uint8_t` for an event type, command status or control code). `odc_c_api.h` documents each one.

### Naming convention

By default, the framework derives the library filename from the port type: `"Type" + "Port"`. For a port with `"Type": "MyCustom"`, it loads `libMyCustomPort.so` (or `.dylib`/`.dll`). This can be overridden with the `"Library"` config key, in which case the library may implement multiple types.

A logger is created per library, named after the library (the same convention as the native C++ ports, eg. `DNP3Port`). So the port above logs to `"MyCustomPort"`, and a library loaded with `"Library": "GoModbusPort"` logs to `"GoModbusPort"` for all of its types. For transforms the default library name is `Type + "Transform"`, . Messages are prefixed with the instance name. Use the host API's `log` from your C code to write to it, and check `should_log` to avoid expensive string formatting when logging is disabled. They work for every kind.

### Template / quick-start

Copy `Code/tests/C_API_tests/mock_c_port.c` (a port) or `Code/tests/CTestModule/CTestModule.c` (a transform) as a starting point. See `odc_c_api.h` for the full API reference.
