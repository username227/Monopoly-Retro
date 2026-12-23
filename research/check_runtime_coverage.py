#!/usr/bin/env python3
"""Verify exact address coverage of the original 99-entry runtime inventory.

Pass the local Ghidra functions.txt export. No executable or decompiled
source is needed. Inputs and outputs remain local; this tool never uploads.
"""
import argparse
import re
from pathlib import Path

FIRST = set("17c7 176a 17ff 028a 0291 02cd 0c98 0cb2 0cd6 0d17 0d43 0d89 0db4 1cb2 1cd6 1cea".split())
SECOND = set("0de1 0e40 0b6b 0b83 1cfd 01f0 01fe 020a 0218 021f 022a 0232 02e6 0364 0369 036e 03be 03fa 0499 04f7".split())

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("inventory", type=Path)
parser.add_argument("--third", type=Path, default=Path(__file__).resolve().parents[1]/"docs/runtime-recovered-logic-03.md")
args = parser.parse_args()
original = re.findall(r"^4976:([0-9a-f]{4})\t", args.inventory.read_text(), re.M | re.I)
third = re.findall(r"^### ([0-9a-f]{4}) — ", args.third.read_text(), re.M)
assert len(original) == len(set(original)) == 99, "Unexpected original inventory"
assert len(third) == len(set(third)) == 63, "Unexpected third checkpoint count"
groups = [FIRST, SECOND, set(third)]
assert sum(map(len,groups)) == len(set.union(*groups)), "Duplicate addresses"
assert set(x.lower() for x in original) == set.union(*groups), "Missing or extra addresses"
print("PASS: 16 + 20 + 63 = 99 distinct originally detected generic runtime entries")
