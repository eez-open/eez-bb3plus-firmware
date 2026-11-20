# piolib

The library of the RP1 PIO, from the `piolib` folder of
https://github.com/raspberrypi/utils, commit `947894d19efe3c65899561b83aeb3517bfb9071d`
(2026-12-02). BSD-3-Clause, see `LICENCE`.

Only the library is here: `piolib.c`, `pio_rp1.c`, `library_piochips.c` and `include/`,
unchanged. `src/cm5/CMakeLists.txt` compiles them with `LIBRARY_BUILD=1`, for the DIN
sampler (`src/cm5/din_sampler.cpp`). It talks to `/dev/pio0` (the `rp1_pio` kernel module)
with ioctls.

`pio_panic` of piolib prints a message and exits the process. `piolib.c` is compiled with
`pio_panic=piolib_exit_panic`, so `pio_rp1.c` calls the `pio_panic` of `din_sampler.cpp`,
which logs the message and returns: a failed ioctl returns its error. The kernel 6.18.50
ends a DMA wait that a signal or a stop (SIGSTOP, gdb) interrupts with ETIMEDOUT, which
piolib treats as "Error communicating with RP1".

To update: copy the same files of a newer commit and change the commit above.
