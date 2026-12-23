# Phase 1 — remaining Pascal runtime contracts

2026-12-23. Static review of the 16-bit Pascal runtime only. The original executable and exports were SHA-256 checked against the earlier checkpoint. These are original explanatory contracts and pseudocode for generic runtime operations, not the game's source code or a reconstruction of its gameplay. Do not use the Ghidra C signatures as an ABI specification: near and far entry points, hidden result buffers, register operands, shared tails and CPU flags matter. All numeric offsets below are hexadecimal unless otherwise noted. BP+offset accounts for PUSH BP; SP+offset is at the entry of a far routine (four-byte return address). Data addresses refer to the runtime DS. The address prefix 4976: is omitted throughout.

Status: **S** = static instructions establish the normal-path behavior; **P** = partial contract, further evidence needed, especially bit-level arithmetic edge cases or DOS device behavior. Neither label implies runtime tests against DOS. Pseudocode describes independent functional equivalents rather than translating the whole binary. 63 distinct previously undocumented entries below; combined with the original 36 distinct addresses, this accounts for all 99 originally detected entries. It does not prove that the compiler runtime contains only 99 entries.

## Startup and termination (4)

### 0000 — runtime initialization [S/P]
Entry is far, no conventional arguments. Initializes DS to relocated 4b47, saves initial ES (PSP) at DS:38, zeroes the data range through 1cfd, then detects CPU class at 00b1. Computes paragraph after stack using SS + ((SP+19)/16), initializes heap limits/cursors, installs error/exit interrupt handlers after saving 19 existing vectors. Prepares standard input/output text records at DS:5f56 and DS:6056 using empty filename, then opens input and output. Does not enter game logic. Native contract: initialize an independent runtime context, standard streams, error state and lifecycle, not obsolete DOS interrupt hooks; exact DOS heap and interrupt side effects are outside the portable layer.

### 00b1 — CPU class detection [S]
Near, stores class byte DS:4c. Starts AX=0, attempts clearing high FLAGS nibble and reads it back. If still all ones, class 0. Otherwise increments to 1, attempts setting nibble; if that does not read all ones, class 2. The caller uses class >=2 to enable 32-bit instruction variants. Do not mistake class 2 for a particular modern CPU model.

### 010f — error termination entry [S/P]
AX is runtime error code; consumes return offset/segment into CX/BX before branching into cleanup at 011a. This is not a normal callable function returning to its caller. Native contract: surface an error code and invoke cleanup once; preserve failure origin in diagnostics, not DOS return addresses.

### 0116 — normal termination [S/P]
AX exit code, clears CX/BX before shared cleanup. Shared cleanup restores DS, saves status and optionally normalizes the error location using the runtime segment chain. Repeatedly consumes a registered exit procedure at DS:2e (clear pointer and I/O error before invoking it). Closes the standard streams, restores saved vectors, emits diagnostic status only if an error address is nonzero, then DOS AH=4c exits with low status byte. Exit-procedure re-registration and vector restoration are significant for a DOS emulator; native applications can use ordinary RAII/error handling instead. Segment chain and installed handlers not dynamically verified.

## Text I/O (15)

The earlier text record layout is corroborated: word handle +0, mode +2, capacity +4, position +8, end +a, buffer far pointer +c, callbacks +10(open), +14(refill/full-buffer), +18(optional flush), +1c(close). Closed d7b0, input d7b1, output d7b2, transitional append d7b3. Existing I/O error is DS:3c. Helpers called through far pointers take a record reference and return a DOS/Pascal error code in AX.

### 0546 — buffered byte output [S]
Near; ES:BX=text record, DX:SI=source, AX=byte count.
```text
if error != 0: return
if mode != output: error = 105; return
while bytes remain:
    n = min(bytes remaining, capacity-position)
    copy n bytes to buffer[position...]
    advance source, position and decrement remaining
    if position == capacity: call full-buffer callback
```
The literal instruction path executes at least once and does not re-check error during its inner loop; normal records require a nonzero capacity and callback progress.

### 059d — ReadLn [S]
BP+6 file pointer; RETF 4. Uses consumer 05bb, which discards input until CR, optionally consumes following LF even across refill, stops at ^Z without consuming it; at physical EOF terminates. Calls optional +18 callback on successful input when installed. Bare LF is not the tested line separator.

### 05dd — WriteLn [S]
BP+6 file; RETF 4. Writes exactly two bytes from DS:50 via 0546 (CR/LF, runtime initialization context), then optional +18 callback if the output succeeds. No native newline translation may be assumed for a byte-format compatibility test.

### 05fe — write completion [S]
BP+6 file; RETF 4. If +1a callback segment word is zero or there is a pending I/O error, return. Otherwise call 0627. This is not always a physical flush.

### 0619 — buffer callback [S]
Near; ES:BX record. Invoke far function at record+14 with record pointer. If AX is nonzero write it to DS:3c. Return with callback's status flags from OR AX,AX (MOV does not change flags).

### 0627 — optional flush callback [S]
As 0619, but pointer at +18. Caller must ensure callback exists.

### 0635 — text character read [S]
BP+6 file; RETF without popping file pointer (a compiler helper). Return AL=1a on pending error, non-input mode (also sets error 104), or exhausted buffer after one refill. Otherwise return buffer[position] and increment position. Literal ^Z is returned as a byte, not interpreted here.

### 067b — Write(char,width) [S]
BP+6 signed width, BP+8 character, BP+a file; RETF 4, retaining file argument. If width>1 output width-1 spaces via 04f7; require no error and output mode, append char at position then flush if full. Invalid output mode error 105.

### 06c6 — Read short string [S]
BP+6 capacity, BP+8 destination pointer, BP+c file; RETF 6. Via 06e9 consume bytes until CR or ^Z (leave delimiter), physical EOF or capacity exhausted. Store payload beginning at destination+1 and set length from bytes written. A normal caller gives positive capacity <=255; zero-capacity edge needs dynamic test because consumer uses a post-decrement loop.

### 0701 — Write short string [S]
BP+6 signed width, BP+8 string pointer, BP+c file; RETF 6. Length from first byte; write max(width-length,0) spaces, then exactly length payload bytes via 0546; empty string writes only padding. No terminator emitted.

### 072d — Read signed long [S]
BP+6 file; RETF retaining file pointer; result DX:AX. Token scanner 0764/0775 skips bytes <=20 except ^Z, collects up to 32 non-whitespace bytes, leaves delimiter unread. Empty token returns 0. Parse through 1848; on carry or unconsumed bytes store error 106 and return 0. Leading/trailing whitespace is not part of token. Overflow and token-capacity behavior require DOS validation.

### 0789 — Write signed long [S]
BP+6 signed width, BP+8 low word, BP+a high, BP+c file; RETF 6. Format signed decimal through 180c, pad on left to requested minimum width, then buffered write. Negative widths do not add padding. No truncation of the formatted number.

### 07bd — Read Real48 [S/P]
Same token model as 072d, but 64-byte token buffer and callbacks 07f6/0807, parser 1a72, result DX:BX:AX; malformed token sets 106 and returns zero. Exact Real48 parser behavior is below.

### 081b — Write Real48 [S/P]
BP+6 digits/mode signed, BP+8 width signed, BP+a/+c/+e Real48 low/middle/high, BP+10 file; RETF 10. Mode>=0 fixed decimal places; negative selects scientific formatting and derives digit parameter from 6-width, capped to at most -2. Use 18ef format buffer, output leading spaces if width exceeds actual length, then buffered bytes. Exponent formatting specifics below.

### 0875 — SeekEof-like text predicate [S/P]
BP+6 file; RETF 4, AL=CL. Initializes CX=1, consumer 088c. Skips whitespace bytes <=20, except ^Z. Stops before first non-space; returns 0 for that byte, 1 if ^Z/physical EOF. Whitespace is **consumed**. Consumer also supports CH bit 0 (stop at CR) and bit 1 (skip no whitespace), but this entry initializes both to zero. Do not rename to ordinary non-consuming Eof.

## Binary files (10)

File candidate record: handle +0, mode +2, record length +4, NUL filename +30. d7b3 is open binary file (distinct from transitional text Append). All wrappers below use DOS INT 21h services. For portable work use explicit byte streams and record sizes, not native structs written wholesale; error mapping must be tested.

### 08b1 — Assign binary [S]
SP+4 source short string pointer, SP+8 file record; RETF 8. Set handle 0 and closed d7b0, zero 44 bytes of remaining header, copy up to 79 filename bytes stopping at NUL; append NUL.

### 08ec — Reset binary [S]
Common path 08fb with AH=3d, AL=DS:4e (file access mode), default handle 0 for empty filename. Same arguments as 08f5.

### 08f5 — Rewrite binary [S]
BP+6 record size, BP+8 file; RETF 6. Select DOS create/truncate 3c, attributes 0, default handle 1 if empty filename. Close previous open d7b3 or require closed d7b0; invalid mode error 102. For named file DOS open/create, on carry save AX as error. Upon success store handle, open mode d7b3, record size. Reset uses the other service.

### 096d — Close binary [S]
SP+4 file; RETF 4. Validate mode via 0992. If handle>4 close with AH=3e; on failure save AX. Set mode closed even if close fails. Handles 0–4 remain DOS-owned.

### 0992 — binary open validation [S]
Near ES:DI file. Compare +2 against d7b3, set 103 if unequal. Return comparison flags (ZF indicates valid), not a C boolean.

### 09a1 — Read one typed record [S]
Select AH=3f, DX=100 (short-read error); enter common 09ad. BP+6 record destination and BP+a file; RETF 4 leaving file argument. Open validation; request +4 record-size bytes via handle, on DOS error store AX; on short transfer without carry set 100.

### 09a8 — Write one typed record [S]
As 09a1 but source buffer, AH=40 and short-write error 101. No return count in these typed-record procedures.

### 0a3f — Seek typed record [S]
BP+6 position low word, BP+8 high, BP+a file; RETF 8. Validate open mode; multiply unsigned 32-bit record position by 16-bit record length, retaining low 32 bits. AH=42/AL=0 absolute seek with CX:DX byte offset. Carry maps DOS AX to I/O error.

### 0a6f — Erase [S]
SP+4 file record; RETF 4. Delete NUL filename at +30 via AH=41; carry sets DS:3c. No mode check at this entry.

### 0a87 — Rename [S]
BP+6 new Pascal filename, BP+a file; RETF 8. Convert new name to temporary 80-byte NUL string, capped 79 bytes or embedded NUL. DOS AH=56 old path DS:DX/new ES:DI. On carry save error and retain old record name; on success replace stored path.

## Command-line handling (3)

### 0ae3 — ParamStr [S/P]
BP+6 parameter index, BP+8 hidden result short-string pointer; RETF 2. If index nonzero call 0b39 to obtain ES:SI and AX length; write one-byte length and bytes to result. For index=0 query DOS version; DOS>=3 finds executable path after double-NUL environment and following word in PSP's environment block. DOS<3 returns empty string. Path length scanned with 256-byte bound. Exact high-index/wrapped-length and malformed environment behavior not assumed.

### 0b32 — ParamCount [S]
No argument; DX=0 then call 0b39; AX=BX token count, RETF.

### 0b39 — command-tail scanner [S]
Near, DX wanted ordinal (0 means count all). PSP stored DS:38. Read tail length at PSP:80; bytes start 81. Skip bytes <=20, scan maximal non-space runs, increment BX for each nonempty token and decrement DX until zero. Returns ES:SI token start, AX byte length, BX count; absent token length zero. No quote interpretation observed. Host argv cannot represent this behavior for quoted raw DOS tails without a separate parser.

## Real48 representation and operations (19)

Encoding: six bytes little endian, byte 0 exponent (0 means zero). For nonzero exponent E, sign is bit 7 of byte 5 and the remaining 39 bits represent fraction F. Value = (-1)^sign * 2^(E-129) * (1 + F/2^39). First operand and result are AX/BX/DX in low-to-high word order; second operand CX/SI/DI. AL and CL are exponent bytes. Numeric format is finite normalized numbers and zero, not IEEE-754 NaN/Infinity. Implement explicit Real48 conversion when reading old data; do not serialize host double bytes. Arithmetic routines manipulate the 40-bit mantissa in a 48-bit scratch value with guard bits; output rounding and intermediate truncation are material. The notes describe the observed paths, not proof of exact numerical equivalence on all inputs. A separate portable reference can test the encoding and conversion without attempting to duplicate the entire Borland runtime.

### 0f96 — subtraction entry [S]
Toggle sign bit of second operand DI; fall through to 0f9a. Result A-B.

### 0f9a — addition [P]
```text
if B.exponent==0: return A
if A.exponent==0: return B
order operands by exponent; if exponent gap >=41 return larger-exponent operand
restore implicit leading bits; make exponent alignment with right shifts
same sign: add mantissas; if carry shift right and increment exponent
opposite signs: subtract; if negative take magnitude and reverse sign;
    if exact cancellation return zero; else left-normalize
add 0x80 at low guard byte, propagate carry; on mantissa carry normalize again
restore exponent and sign; if exponent increment wraps, report carry
if normalization exponent reaches zero, return zero
```
The early exponent-gap cutoff and truncated shifts make naive double addition insufficient as exact oracle. Wrapper 12ab handles carry. Sign/flags at cancellation and exponent bounds require tests.

### 105d — multiplication [P]
Zero input yields zero. XOR operand signs. Restore implicit mantissa bits, multiply via fast path for sparse low words or 16-bit partial products, retain high product, normalize, adjust combined exponent by bias, round by adding guard 0x80. Carry propagation may require one more exponent increment. Restore sign/exponent; underflow path returns zero. Exact partial-product truncation and overflow detection still need bit-vector testing.

### 1160 — division [P]
Zero numerator returns zero. Sign from XOR of operands, exponent difference. Restore implicit leading bits; repeated compare/subtract/left shift with carry creates quotient chunks. Assemble and normalize quotient, reuse multiplication's final rounding/exponent path. Wrapper checks denominator zero first. No claim yet that arbitrary host floating division rounds identically.

### 11d7 — signed comparison [S/P]
Returns flags. Different signs: branch and derive ordering from sign. Same signs: use magnitude comparison 11ee, invert carry for negative unequal values. Comparison of canonical zero and negatives is expected; test noncanonical zero payload/sign and flags combinations.

### 11ee — magnitude comparison [S]
Compare AL vs CL (exponents), then DX/DI, BX/SI, AH/CH (mantissa words/digits) in priority order. Equal exponent zero returns equality without inspecting remaining words. Intended callers handle sign.

### 1201 — signed 32-bit integer to Real48 [S]
Input DX:AX signed. If zero, result all zero; otherwise sign from original DH; compute absolute value in 32-bit words (including INT32_MIN), normalize to high implicit bit, decrement exponent from A0/90/88 depending on leading zero words/bytes, retain original sign. Result AX/BX/DX. Any int32 is exactly representable by 40 significant bits.

### 123d — Real48 to signed long [S/P]
Input AX/BX/DX, CH=0 truncate or nonzero round. Exponent >A0 carries error. Restore leading one; shift magnitude by A0-E, retaining guard byte. If round selected add one when guard >=0x80. For shifts >32 return zero; shift=32 handles exact half threshold. Apply sign; compare sign of signed 32-bit result with original and carry on overflow. This suggests ties round away from zero, not ties-to-even. Validate extreme edge flags and noncanonical inputs.

### 12ab — checked add [S]
Far wrapper calling 0f9a; on carry runtime error 205 otherwise RETF.

### 12b1 — checked subtract [S]
Far wrapper calling 0f96; on carry error 205, otherwise RETF.

### 12bd — checked multiply [S]
Far wrapper calling 105d; on carry error 205, otherwise RETF. Nearby unlisted 12b7 copies first operand to second before falling through (square).

### 12c3 — checked divide [S]
If CL==0 error 200; else call 1160. Carry error 205, otherwise RETF.

### 12cd — checked compare [S]
Far wrapper calls 11d7 and returns flags unchanged.

### 12d1 — long-to-real [S]
Far wrapper calls 1201 and returns AX/BX/DX.

### 12d5 — Trunc [S]
CH=0 then 123d, return DX:AX, carry error 207.

### 12dd — Round [S]
CH=1 then 123d, return DX:AX, carry error 207. Half magnitude rounds up as observed above.

### 12f7 — preserve second operand add [S]
Near helper saves DI/SI/CX, calls 0f9a, restores second operand, returns. The flags produced by callee survive POP instructions.

### 1315 — preserve second operand divide [S]
Near helper saves DI/SI/CX, calls 1160, restores, returns.

### 1384 — square root [S/P]
Input AX/BX/DX. Return zero if exponent zero, error 207 if sign negative. For positive x, initialize candidate y using exponent halving (byte arithmetic with bias) and same fraction bits. Iterate y_new=(x/y+y)/2 by dividing, adding, decrementing exponent. Compare exponent of y_new-y to initial estimated exponent minus 20; repeat until below threshold. Return latest estimate. Exact initial encoding and exponent tests, including extreme values and cancellation flags, remain provisional. Native sqrt is a mathematical reference only, not an established bit-exact equivalent.

## Numeric text operations (12)

### 180c — signed integer decimal output [S]
DX:AX input; ES:DI points to end of output buffer. Convert signed magnitude with 1828 base10, write minus before digits if negative. DI points to first byte, CX length. No NUL added; handles minimum int32 through wordwise negation.

### 1828 — unsigned integer radix output [S]
BX:AX split magnitude (BX high), SI radix, ES:DI end, CX original end. Divide high then low word with remainder propagation, emit digit backward using ASCII 0..9/A..F, repeat until quotient zero. Return start DI and length CX. Intended valid bases e.g. 10/16; zero emits one digit.

### 1848 — signed integer parser [S/P]
ES:DI bytes, CX length; result DX:AX, carry status. Accept optional +/- then decimal digits or '$' and hex digits (ASCII lowercase folded). Consume until invalid char/end, leave DI/CX at failure/remainder. Decimal path checks high bits, multiplies by ten via shifts/adds and adds digit; apply sign and check signed sign consistency; hex shifts by four with carry overflow and applies optional negation modulo 32 bits. Decimal unusual overflow cases and exact carry/offset when invalid remain to test. Do not substitute strtol without checking grammar and width.

### 18ef — Real48 format core [S/P]
AX/BX/DX real, signed CX formatting parameter, ES:DI output. Clamp parameter to [-11,11], obtain 12 decimal digits and exponent from 19e7. For fixed mode round at fractional cut using next digit >=5, propagate decimal carry; for scientific mode choose significant digit cut similarly. Emit optional minus; fixed mode emits integer part (0 if exponent negative), optional dot and requested digits, padding zeros as required. Scientific mode emits leading blank or minus, digit, optional dot/digits, 'E', exponent sign and two digits. Return CX output count, DI original start. Exact behavior near decimal rounding ties, exponent limits and zero not certified.

### 19db — decimal digit fetch [S]
Near internal helper with caller BP frame; read digit at BP+SI-14, increment SI; if NUL, return ASCII '0' and leave SI on terminator. Used to pad formatter without separate digit buffer expansion.

### 19e7 — Real48 to 12 decimal digits [P]
Input AX/BX/DX, ES:DI digit buffer. Zero writes twelve zero characters plus NUL. Nonzero clear sign, estimate decimal exponent from binary exponent using signed scaling by 77/256; normalize by power-of-ten routine (1b5c) and possibly multiply by 10, adjust decimal exponent. Shift mantissa to fixed point, extract leading nibble, multiply fractional remainder by ten via shifts/adds for each of 12 digits, NUL terminate; return decimal exponent in CX. Scaling/underflow and exact trailing digits require differential tests.

### 1a72 — Real48 parser [P]
ES:DI token, CX remaining length. Initialize accumulator to zero. Consume possible leading space/sign, decimal digits, optional dot and fractional digits, optional e/E with integer exponent parser. Fraction count subtracts from exponent; combine and scale accumulator via 1b5c (if exponent below -36, split scaling). Apply negative sign only for nonzero result. Returns AX/BX/DX, DI/CX parser cursor, carry on error. Certain bounds (-64/+64) evident, but input grammar and overflow interactions still require tests.

### 1b1e — digit accumulation [S/P]
Near, caller BP temporary real at BP-8/-6/-4; ES:DI and CX input. Consume successive digit bytes, increment digit count BX and input cursor. Convert digit to Real48, multiply accumulated value by ten through 1be8, add digit through 0f9a, store updated temporary. Stop on non-digit, exhausted bytes or carry, return flags/count. Intermediate rounding occurs per digit.

### 1b5c — decimal scaling [P]
Input real AX/BX/DX and signed CL exponent; valid internal range -38..38. Select cached power-of-ten for multiple of four from CS:1bac, multiply table value by ten for remaining exponent low bits. Apply multiply for positive exponent or divide for negative exponent (branch on saved sign). Carry on outside range. Table and rounding validation necessary before treating as exact decimal oracle.

### 1be8 — multiply by ten [P]
Optimized near positive magnitude path. Restore leading bit, form mantissa + mantissa/4 (1.25) via shifts/adds, exponent +3 (factor 8), normalize on overflow, add 0x80 guard rounding, adjust exponent if carry. Clear implicit bit before return; carry on exponent overflow. Caller uses positive real in digit parsing/scaling; negative behavior not established.

### 1c36 — Str signed long to short string [S]
BP+6 capacity, BP+8 destination pointer, BP+c width, BP+e/+10 integer low/high. RETF 12. Format decimal via 180c. Clamp width to capacity, truncate digit count to capacity, choose output length max(width,digit count), store length then left spaces then leading retained formatted bytes. This truncates on the right if capacity too short. Width signed and capacity intended nonnegative.

### 1c81 — Val short string to signed long [S/P]
BP+6 pointer to error-position word, BP+a input string; RETF 8. Skip leading ASCII spaces only, call 1848 on remainder. If carry or nonzero remainder, error code = DI minus length-byte address (one-based position), result DX:AX zero. Success error code zero. Empty and all-space inputs need explicit tests; trailing spaces are not automatically accepted.

## Additional entries absent from the initial 99-row inventory

These addresses are established by direct disassembly of the runtime bytes, not new automatically detected function counts. Some are internal callbacks or alternate entries, not standalone exported functions.

- 0339 SetTextBuf-like: record and externally supplied far buffer/capacity, replace +4 and +c/+e and zero +8/+a.
- 03ba flush-only entry to text close body, sets AL=0 (does not close).
- 040b input buffer callback: DOS read up to capacity, set end=bytes read or zero on error, set position=0, return error or zero.
- 043b output buffer callback: exchange position with zero, write that many bytes and return 101 on short count, DOS error on carry, otherwise 0.
- 0460 device output callback: same buffer exchange/write but does not check short count.
- 0480 close-handle callback: handles <=4 unchanged; otherwise DOS close; return error or zero.
- 05bb/05d0 ReadLn scanning/CRLF across buffer boundary; 06e9 string consumer; 0764/0775 and 07f6/0807 numeric token consumers; 088c whitespace predicate consumer (see corresponding main routines).
- 0951 binary truncate at current position: validate open, DOS write with byte count zero; report error on carry.
- 09d7/09de block read/write common 09e3: validate open, request low 16 bits of count*record_size bytes, return complete records transferred through optional pointer (quotient bytes/record_size). If result pointer null, short record count reports 100/101. Error sets output count zero when pointer supplied. Zero record size invalid and untested.
- 0eaf text open callback: empty names select standard input/output; DOS open/create otherwise. Install +14 refill or write callback and +18 optional device flush and +1c close callback. Append regular file seeks near end, examines up to 128 trailing bytes for ^Z, seeks to it and truncates if found (0f3c helper); changes mode to output. Device IOCTL branch selects immediate flush.
- 12b7 square entry, 1301/130b register-preserving subtraction/multiplication, 131f integer-part-as-Real48 (clear fractional mantissa bits) and 1370 real fractional-part candidate (x-truncated x). Not all math library routines in intervening ranges have been classified.
- 1787 Real-valued random: call RNG step, normalize returned 32-bit state into Real48 with initial exponent 128, shift until high bit set; exponent zero for zero state. Mathematical range [0,1) and value state/2^32, pending direct emulation. This is separate from bounded integer random 176a. 17a4 appears to contain alternate math/interrupt encoding, not a verified entry.

## Corrections to older notes

- Previous 37/99 progress was a counting error. The first report lists 16 distinct addresses; second lists 20 (8 text-file entries, not 9). This document covers the remaining 63. The machine-checked address count is authoritative.
- 03be verified +14 output flush, +1c close callback; 03fa preserves ES:DI around far callback, nonzero AX saved; 0364/0369/036e restores closed mode on nonzero callback status. 02e6 text record filenames start +30, 128-byte buffer +80.
- Runtime function boundaries are not all unique: many shared tails and alternate entries. No gameplay data or algorithm copied in this phase.
- Static runtime contracts are now accounted for across the original 99 entries. Exact Real48 arithmetic and DOS side effects still require validation; additional runtime entry points, especially other math functions and CRT segment, remain outside this 99-entry inventory. No claim of exhaustive runtime reconstruction.
