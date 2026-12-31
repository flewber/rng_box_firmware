// The random-bit queue over a power-off (D122). The simulations draw from trng.h's queue; it is
// filled while someone uses the box. Clock minute updates never start, save or load it.
#pragma once
void trng_store_wake();   // a user wake: read the saved bits back, delete the file, start filling
void trng_store_sleep();  // before a switch-off: stop filling and save (nothing if never started)
void trng_store_drop();   // storage mode, empty battery: stop filling and forget the bits
