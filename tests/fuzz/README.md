# Fuzzing

`fuzz_smoke.cpp` is a deterministic mutation fuzzer that runs in every CI build (`ctest -L fuzz`, 20 000 iterations):

    SerivexaFuzzSmoke [iterations] [seed]

Each iteration generates a random document, mutates its SVXB, JSON and legacy encodings (byte flips, inserts,
deletes, truncation, block duplication) and feeds them to every decoder. Besides "no crash / no sanitizer report" it
checks properties of accepted inputs: SVXB re-encoding is stable (and canonical when the input has no F32 tag), JSON
`write ∘ parse` is a round trip, legacy-decoded objects can be written again.

Run longer locally, e.g. `SerivexaFuzzSmoke 5000000 12345`. Coverage-guided libFuzzer targets are planned for v0.2.
