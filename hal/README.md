# HAL

This folder contains all HAL implementations for embedded applications.
Applications should be able to include headers defined in [include/] and
then one of the implemations should be implemented and linked. All
implementations should implement the same api past some hardware-specific
initialization routine.

Board and chip definitions live in [platforms/boards/](../platforms/boards)
and [platforms/chips/](../platforms/chips). A HAL implementation should be
`target_compatible_with` the chip it supports.

## Pins

`DigitalOut` and `DigitalIn` claim their pin when constructed (see
[include/unique_pin.hpp](include/unique_pin.hpp)), so two objects can never
drive the same pin. The claim registry is chip-agnostic and has a translation layer so special chips can define pins with other structures than a continuous index.
