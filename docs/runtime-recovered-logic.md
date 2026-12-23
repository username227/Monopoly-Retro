# Runtime recovered logic — first implementation checkpoint

2026-12-23. Independently checked against the uploaded Ghidra disassembly for the entries below. Pseudocode describes behavior, not original source. No DOSBox validation yet. All arithmetic is unsigned unless specified. Short strings contain a length byte followed by payload; no NUL terminator required. Far-call stack offsets below include the four-byte return address. Preserve valid caller buffer capacities.

## RNG: 4976:17c7, 176a, 17ff

State low word DS:003e, high word DS:0040. Near helper 17c7 returns DX:AX and stores both words. Its shift/add sequence contributes 0x0808 times old low word to high word and 0x8405 times old high word modulo 65536 (5 + 0x0400 + 0x8000). With the previously identified low multiplier 8405h this yields:

```cpp
uint32_t advance(uint32_t& state) {
    state = state * UINT32_C(0x08088405) + UINT32_C(1);
    return state;
}
uint16_t random_bounded(uint32_t& state, uint16_t bound) {
    return uint16_t((uint64_t(advance(state)) * bound) >> 32);
}
uint32_t seed_from_dos_time(uint16_t cx, uint16_t dx) {
    return uint32_t(cx) | (uint32_t(dx) << 16);
}
```

176a takes word at SP+4, RETF 2, returns AX. Zero bound still advances state and returns zero. 17ff invokes DOS INT 21h AH=2Ch; CX contains hour/minute, DX second/hundredth; stores raw words as above. No parameters, RETF. Verify initial seed and exact sequence in DOSBox.

## I/O and stack

- 028a IOResult: exchange DS:003c with zero; return previous word AX; RETF.
- 0291: if DS:003c != 0, transfer to common error handler with AX=error; otherwise RETF. Error handler target 4976:010f (linear alias 4000:986f).
- 02cd: AX requested stack bytes; if AX+512 overflows 16 bits, or AX+512 >= SP, or SP-(AX+512) < DS:003a, transfer to error handler with AX=202. Otherwise RETF. Native stack implementation need not mimic DOS addresses, but preserve relevant error semantics.

## Short strings

```text
0c98 assign(dst, src):
    n = src.length
    dst.length = n
    copy n payload bytes forward
0cb2 bounded_assign(dst, src, limit):
    n = min(src.length, low_byte(limit))
    dst.length = n
    copy n payload bytes forward
0cd6 copy(dst, src, signed16 index, signed16 count):
    index = max(index, 1)
    n = max(0, min(src.length - index + 1, max(count,0)))
    dst.length = n
    copy n bytes starting at one-based index
0d17 concat_in_place(dst, src):
    old = dst.length
    n = min(src.length, 255-old)
    dst.length = old+n
    copy n source payload bytes forward to dst payload + old
0d43 pos(needle, haystack):
    if needle.length == 0 or needle.length > haystack.length: return 0
    scan candidate positions from first to last
    return first one-based exact byte match, or 0
0d89 compare(left,right):
    compare unsigned payload bytes through min(lengths)
    if unequal return comparison flags from first unequal byte
    otherwise compare lengths and return flags
0db4 char_to_string(dst, ch):
    dst.length = 1
    dst.payload[0] = low_byte(ch)
```

ABI: 0c98 and 0d17 source far pointer SP+4, destination SP+8, RETF 4 (destination retained by caller). 0cb2 limit SP+4, destination SP+6, source SP+10, RETF 10. 0cd6 count SP+4, index SP+6, source SP+8, destination SP+12, RETF 8. 0d43 BP+6 haystack, BP+10 needle, AX result, RETF 8. 0d89 right SP+4, left SP+8, flags result (not ordinary integer return), RETF 8. 0db4 char SP+4, destination SP+6, RETF 2. Forward-copy alias behavior and segment wrapping not yet validated.

## Memory and character helpers

```text
1cb2 move(src,dst,count):
    if source offset < destination offset:
        copy count bytes backward
    else:
        copy count bytes forward
1cd6 fill(dst,count,value):
    repeat count times: write low_byte(value)
1cea upcase(ch):
    if 0x61 <= ch <= 0x7a: ch -= 0x20
    return ch
```

1cb2 compares offsets only, not segment-linear addresses; native memmove is appropriate for ordinary valid flat-memory buffers, but not necessarily equivalent for unusual far-pointer aliases. Source SP+10, destination SP+6, count SP+4, RETF 10. 1cd6 destination SP+8, count SP+6, value SP+4, RETF 8. 1cea input SP+4, AL result, RETF 2.

## Coverage

16 entries documented here (3 RNG, 3 error/stack, 7 strings, 3 memory/character). Remaining 83 of the 99 registry entries still need equivalent implementation-level documentation, especially Real48, file I/O, numeric conversion, Insert/Delete and startup/termination. No raw assembly or full decompiler output included. Do not treat this checkpoint as complete Phase 1.
