# Runtime recovered logic — second checkpoint

Static review of actual Ghidra export, 2026-12-23. No DOSBox validation. This supplements runtime-recovered-logic.md. Addresses in segment 4976. Pseudocode is independently expressed; raw exports remain local.

## Strings and arithmetic
- 0de1 Insert: BP+6 signed index, BP+8 destination capacity, BP+10 destination far pointer, BP+14 source far pointer. Clamp index to at least 1. Construct temporary short string from Copy(dst,1,index-1), concatenate source, concatenate Copy(dst,index,255), bounded assign to destination using capacity. Intermediate concatenation caps at 255. Two 256-byte stack temporaries; RETF 12. Source alias safe because final write occurs after reading both inputs.
- 0e40 Delete: BP+6 signed count, BP+8 signed index, BP+10 destination far pointer. Return unchanged if count<=0 or index<=0 or index>255. Clamp count to 255. Construct Copy(dst,1,index-1) + Copy(dst,index+count,255), assign with limit 255. RETF 8. Two 256-byte temporaries.
- 0b6b forward copy: source SP+10, destination SP+6, count SP+4. Copy bytes in increasing address order; restore DS, RETF 10. Not interchangeable with memmove for overlapping destination above source.
- 0b83 multiply: operands DX:AX and BX:CX; result DX:AX low 32 bits. If DS:004c >=2 use 32-bit CPU path, otherwise compute low-word product plus cross products into high word modulo 65536. RETF. Native equivalent uint32_t(a*b) with unsigned operands.
- 1cfd zero globals: ES=DS, clear words from DS:0052 through DS:61a1 inclusive, DI ends at 61a2, CX=0, AX=0, near RET.

## Diagnostics
- 01f0: output bytes at DS:BX until NUL, using 0232, increment BX after each.
- 01fe: output AL as three decimal digits with leading zeros, using 020a for hundreds and tens, then remainder plus ASCII zero.
- 020a: unsigned AL divided by CL, emit quotient plus ASCII zero, return remainder in AL. Caller must supply nonzero divisor and digit-sized quotient.
- 0218: print AX as four uppercase hex digits, high byte then low, falls through to 021f.
- 021f: print AL as two uppercase hex digits, high nibble then low, falls through to 022a.
- 022a: output nibble plus 0x30, add 7 if result >=0x3a, falls through to 0232.
- 0232: DL=AL, AH=6, DOS INT 21h, near return. DL=ff has special DOS input semantics; normal diagnostic characters do not use it.

## Text file record (candidate layout from 02e6)
Offsets: +0 handle word, +2 mode word, +4 capacity word, +6 unknown zero word, +8 buffer position, +10 buffer end, +12 far buffer pointer, +16 open callback, +20 onward callback/auxiliary fields, +48 filename (80 bytes), +128 embedded buffer (128 bytes). Modes d7b0 closed, d7b1 input, d7b2 output, d7b3 append transitional.
- 02e6 Assign: zero handle, set closed mode, capacity 128, zero words +6/+8/+10, buffer pointer to record+128, open callback 4976:0eaf, zero 28 bytes starting +20. Copy at most 79 bytes from Pascal filename, stop at embedded NUL, append NUL.
- 0364 Reset, 0369 Rewrite, 036e Append: shared open path. Close if mode input/output; reject other nonclosed modes with IOResult 102. Set requested mode, zero buffer position/end, invoke open callback; failure restores closed mode (callback status branch needs assembly verification).
- 03be Close: input invokes close callback; output invokes flush then close; other modes set IOResult 103. Set closed mode after callbacks. Exact callback offsets pending.
- 03fa callback dispatcher: call far callback selected by record and offset; store nonzero returned error in DS:003c, leave previous error unchanged on success. Exact register preservation pending.
- 0499 buffered input: if existing I/O error return; if not input mode set 104. Refill when position equals end; stop on empty refill. Invoke consumer callback on available bytes, update position by bytes consumed, repeat while callback requests continuation. Callback ABI pending.
- 04f7 padding: if existing I/O error return; if not output mode set 105. Write spaces into remaining buffer capacity, update position, invoke buffer callback when full, repeat until requested DX count exhausted. Exact zero-count behavior and callback failure handling pending.

## Coverage
20 additional distinct entries described (5 string/arithmetic/global, 7 diagnostics, 8 text-file entries). Combined with previous 16 = 36/99 entries, with some callback details provisional. The subsequent third checkpoint accounts for the remaining 63 original entries; see runtime-recovered-logic-03.md and the cumulative status report. Runtime verification remains open.
