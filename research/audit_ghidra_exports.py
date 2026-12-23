#!/usr/bin/env python3
"""Read-only structural index of paired Ghidra text exports.

Reports function boundaries and literal multiplication hints, not program
instructions, recovered implementation, or inferred field semantics.
"""
import argparse
import collections
import csv
import pathlib
import re
import sys

C_HEADER = re.compile(r"^/\* ===== ([0-9a-fA-F]+:[0-9a-fA-F]+) (\S+) ===== \*/$")
A_HEADER = re.compile(r"^===== ([0-9a-fA-F]+:[0-9a-fA-F]+) (\S+) =====$")
ADDRESS = re.compile(r"^[0-9a-fA-F]+:[0-9a-fA-F]+$")

def sections(path, header):
    result = {}
    item = None
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        match = header.fullmatch(line)
        if match:
            address, name = match.groups()
            address = address.lower()
            if address in result:
                raise ValueError(f"duplicate entry: {address} in {path}")
            item = {"name": name, "start": number, "lines": []}
            result[address] = item
        elif item is not None:
            item["lines"].append(line)
    return result

def inventory(path):
    result = {}
    in_functions = False
    for line in path.read_text(encoding="utf-8").splitlines():
        if line.strip() == "FUNCTIONS":
            in_functions = True
            continue
        if not in_functions:
            continue
        cols = line.split("\t")
        if len(cols) >= 5 and ADDRESS.fullmatch(cols[0]):
            addr = cols[0].lower()
            if addr in result:
                raise ValueError(f"duplicate inventory entry: {addr}")
            result[addr] = cols[1]
    if not result:
        raise ValueError("no inventory entries")
    return result

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("function_inventory", type=pathlib.Path)
    p.add_argument("decompiled", type=pathlib.Path)
    p.add_argument("disassembly", type=pathlib.Path)
    p.add_argument("--stride", type=lambda value: int(value, 0), action="append", default=[])
    args = p.parse_args()
    if any(s <= 0 for s in args.stride) or len(set(args.stride)) != len(args.stride):
        p.error("strides must be distinct positive integers")
    expected = inventory(args.function_inventory)
    c = sections(args.decompiled, C_HEADER)
    asm = sections(args.disassembly, A_HEADER)
    if set(c) != set(expected) or set(asm) != set(expected):
        raise ValueError("function address sets differ across exports")
    patterns = [re.compile(r"\*\s*0x" + format(s, "x") + r"\b", re.I) for s in args.stride]
    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    writer.writerow(["address", "name", "c_header_line", "asm_header_line",
                     "warning_lines"] + [f"mul_0x{s:x}_lines" for s in args.stride])
    totals = collections.Counter()
    for address, name in expected.items():
        if name != c[address]["name"] or name != asm[address]["name"]:
            raise ValueError(f"name mismatch: {address}")
        lines = c[address]["lines"]
        warnings = sum("/* WARNING:" in line for line in lines)
        counts = [sum(bool(pattern.search(line)) for line in lines) for pattern in patterns]
        writer.writerow([address, name, c[address]["start"], asm[address]["start"], warnings, *counts])
        totals["functions"] += 1
        totals["warning_lines"] += warnings
        for stride, count in zip(args.stride, counts):
            totals[f"0x{stride:x}_functions"] += bool(count)
            totals[f"0x{stride:x}_lines"] += count
    print(dict(totals), file=sys.stderr)

if __name__ == "__main__":
    main()
