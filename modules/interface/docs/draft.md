This is the hardware and software interface between BB3+ and the DIB modules.
Primarily, this documentation is intended for embedded software engineers and we will mention hardware details only if they are related to the software engineer's perspective.
BB3+ has 5 hardware slots, each capable of hosting a DIB module. These slots provide both power and communication interfaces necessary for the operation of the modules.
Each DIB module communicates with the BB3+ through a defined protocol over the communication interface, allowing the BB3+ to control and monitor the module's functionality. The power interface ensures that each module receives the necessary voltage and current for its operation.
BB3+ can communicate with 5 hardware slots using SPI or USB.
BB3+ also supports any number of virtual slots (more about them later).

Communication interfaces supported by BB3+:
    - SPI
        - with 5 hardware slots
    - USB
        - with 5 hardware slots
        - additional USB ports (2 on the back panel and 1 on the front panel)
    - UART
        - UART on back panel I/O header
    - RS485
        - RS485 on back panel I/O header
    - Ethernet
        - Ethernet on back panel
        - TCP/IP
        - UDP
    - In-process communication within the BB3+ application
        - Dynamic linking mechanisms
            - Dynamic Link Library (DLL, Windows)
            - Shared Object (SO, Linux)
            - Dynamic Shared Object (DSO, macOS)
        - Scripting
            - Embedded scripting languages (e.g., MicroPython, Embedded Lua, Embedded JavaScript)
            - Applet projects created with the EEZ-Studio
                - EEZ Flow
                - EEZ GUI

All communication interfaces uses the same protocol with some variations specific to each interface type.

Protocol is stream of tagged values (fields) sent from BB3+ to DIB Modules and from DIB Modules to BB3+. Each field consists of a type identifier and the associated data, allowing flexible and extensible communication between the BB3+ and the DIB modules.

<TAG_ID:2 bytes><TAG_VALUE: N bytes><TAG_ID:2 bytes><TAG_VALUE: N bytes><TAG_ID:2 bytes><TAG_VALUE: N bytes>...

Type identifier is 16 bits wide, allowing for 65536 unique tag types. Some tag types also defines the size of the associated data and some tag types needs additional information to interpret the associated data correctly which is provided within the associated data at the header of the associated data.

Value types:
    - String
        - UTF-8 encoded text
        - Value header (32 bit) specifying the length of the string in bytes
    - Integer
        - 8-bit signed/unsigned integer
        - 16-bit signed/unsigned integer
        - 32-bit signed/unsigned integer
        - 64-bit signed/unsigned integer
    - Float
        - 32-bit floating point number
        - 64-bit floating point number
    - BLOB
        - Binary Large Object (arbitrary binary data)
        - Value header (32 bit) specifying the length of the BLOB in bytes

Communication starts with DIB modules sending an initial ASSETS field (value type is BLOB). This field contains information about the assets available on the DIB module, allowing the BB3+ to understand the capabilities and resources of the module before initiating further communication.
This BLOB is created with EEZ Studio. EEZ Studio generates .c and .h files containing the binary representation of the assets, which can be included in the DIB module firmware.

Assets created with EEZ Studio includes:
    - Metadata
        - Information about DIB Module capabilities and configuration
    - EEZ-GUI resources
    - EEZ-Flow resources
    - Other custom resources

Here is the screenshot of EEZ Studio showing the metadata definition interface.

![alt text](image.png)

Metada contains information about channels supported in DIB Module. DIB Module can support any number of channels
BB3+ currently supports following type of channels:
    - Power
        - SCPI and default GUI
        - Advanced settings page is defined within DIB Module as GUI resource described in assets
        - Support for custom GUI defined as GUI resource described in assets
    - Digital Input
        - SCPI and default GUI
        - Support for custom GUI defined as GUI resource described in assets
    - Digital Output
        - SCPI and default GUI
        - Support for custom GUI defined as GUI resource described in assets
    - Analog Input
        - SCPI and default GUI
        - Support for custom GUI defined as GUI resource described in assets
    - Analog Output
        - SCPI and default GUI
        - Support for custom GUI defined as GUI resource described in assets
    - PWM Source
        - SCPI and default GUI
        - Support for custom GUI defined as GUI resource described in assets
    - Relay
        - SCPI and default GUI
    - Route
        - SCPI and default GUI
    - Temperature
        - SCPI and default GUI

In SCPI channel X on slot n is denoted as:
    - if n is less then 10, and X is less than 100
        - (@nXX), i.e. (@101) if slot is 1 and channel index is 1.
    - in n is greater or equal 10 and X is less then 100
        - (@nnXX), i.e. (@2111) if slot is 21 and channel index is 11.
    - in all other cases:
        - (@nnnXXX), i.e (@001123) if slot is 1 and channel index is 123

Each channel type supported by BB3+ defines:
    - set of configuration parameters
        - constant values defined in Metadata, doesn't change in runtime
        - i.e. POWER_U_MIN: minimal value of voltage output in Power channel
    - set of variable parameters that can be transferred between BB3+ and DIB module inside protocol stream
        - values that changes in runtime
        - each variable parameters has its own tag/field identifier
        - e.g. POWER_U_SET is used in Power modules and BB3+ can change voltage output value by sending this field 

DIB module can specify in metadata a new custom configuration and variable parameters:
    - there is generic SCPI command/query to get/set value of these parameters by tag id or by name

DIB Module can also specify custom type of channels which can only have custom configuration and variable parameters.

There is also:
    - predefined (specified by BB3+) DIB module configuration and variable parameters
    - custom, defined in Metadata, DIB module configuration and variable parameters with SCPI commands to get/set its values.

EEZ Flow actions to read configuration parameters and get/set variable parameters.
    - DibReadConf
    - DibSetParam
    - DibGetParam

BB3+ has its own copy of all DIB Module parameters, so it is always available when SCPI or GUI asks for it - i.e. it doesn't require round trip to DIB module each time. Communication stream is used to update values in both BB3+ and DIB Module.