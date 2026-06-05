# Introduction

## Architecture

- BB3+
- 5 slots, N virtual slots
- Different module types
- Different comm interface
- Transport specifics:
    - master/slave (SPI)
        - master always initiate communication
    - bidirectional (UART, RS485, USB, Ethernet)
- Same protocol
    - no special signaling: message frame out, message frame in
    - message: [cmd data?]*
    - Commands:
        - predefined
        - user defined


# Type of channels

## Power

- DCP405: (@n01)
- DCM220, DCM224: (@n01-@n02)

## Digital Input

- MIO168:  (@n01)

MEASure:DIGital[:BYTE]?
SENSe:DIGital:RANGe
SENSe:DIGital:RANGe?
SENSe:DIGital:SPEed
SENSe:DIGital:SPEed?

## Digital Output

- MIO168: (@n02)

SOURce:DIGital:DATA[:BYTE]
SOURce:DIGital:DATA[:BYTE]?
SOURce:DIGital:MODE?
SOURce:DIGital:FUNCtion...

## Analog Input

- MIO168: (@n03-@n06)

getMeasureMode/setMeasureMode
getMeasureCurrentRange/setMeasureCurrentRange
getMeasuredVoltage/

MEASure[:SCALar][:VOLTage][:DC]?

## Analog Output

- MIO168: (@n07-@n10)
- SMX46: (@n01), (@n02)

getSourceMode/setSourceMode
getSourceCurrentRange/setSourceCurrentRange
getSourceVoltageRange/setSourceVoltageRange
outputEnable/isOutputEnabled
getVoltage/setVoltage
...

## PWM Source

- MIO168: (@n11-@n12)

SOURce:PWM:STATe
SOURce:PWM:STATe?
SOURce:PWM:DUTY
SOURce:PWM:DUTY?
SOURce:PWM:FREQuency
SOURce:PWM:FREQuency?

## Relay/Route

n - slot number

MUX14D
    - (@n01) ADIB1, (@n02) ADIB2
    - (@n03?) EXT
    - (@n11-@n17): P1.1 -> P1.7
    - (@n21-@n27): P2.1 -> P2.7

PREL6
    - (@n01 - @n06)

SMX46:
    - (@n03) Power Relay
    - (@n11-@n16) Signal Relays
    - (@n21-@n26) Signal Relays
    - (@n31-@n36) Signal Relays
    - (@n41-@n46) Signal Relays

- isRouteOpen
- routeOpen
- routeClose

ROUTe:CLOSe
ROUTe:CLOSe?
ROUTe:CLOSe:EXCLusive
ROUTe:OPEN
ROUTe:OPEN?
ROUTe:LABel:COLumn
ROUTe:LABel:COLumn?

SYSTem:RELay:CYCLes?


## Temperature

Samo MUX14D ima ovakav kanal: (@n31)

- measureTemperature

MEASure[:SCALar][:VOLTage][:DC]? [<channel>]

Napomena:
    Na power kanalima se temperatura mjeri sa
    ```SYSTem:MEASure[:SCALar]:TEMPerature[:THERmistor][:DC]? CH1|CH2|...```
    Možda bi i power kanali mogli podržati `MEASure[:SCALar][:VOLTage][:DC]? [<channel>]`
    S tim da je onda power kanal može imati i Temperature capabilities. Tj neki kanal može biti i Power i Temperature. Drugi način je da se Temperature prikaže kao drugi kanal. Npr. na DCP-u imamo @n01 što je power kanal, a mogli bi imati i @n02 što je temperature kanal.