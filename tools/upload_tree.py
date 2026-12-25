#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
#
# Copies the files of one folder to an existing folder on the badge, over one
# badgelink connection. Files that are there with the same size are
# skipped: run it again after a break, and it goes on.
#   badgelink/tools/.venv/bin/python tools/upload_tree.py <folder> <folder on the badge>

import os
import sys
import time

tools = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../badgelink/tools")
sys.path.insert(0, tools)
from badgelink import Badgelink, BadgelinkConnection, BadgeUSB  # noqa: E402

src, dst = sys.argv[1], sys.argv[2]
link = Badgelink(BadgelinkConnection(BadgeUSB()))
have = {e.name.upper() for e in link.fs_list(dst)}
start, sent, bad = time.time(), 0, 0
names = sorted(n for n in os.listdir(src) if os.path.isfile(os.path.join(src, n)))
out = sys.stdout
for i, name in enumerate(names):
    path, target = os.path.join(src, name), f"{dst}/{name}"
    data = open(path, "rb").read()
    if name.upper() in have and link.fs_stat(target).size == len(data):
        continue
    for attempt in range(3):
        sys.stdout = open(os.devnull, "w")
        try:
            link.fs_upload(target, path)
        except Exception as e:
            sys.stdout = out
            print(f"{name}: {e!r}, attempt {attempt + 1}", flush=True)
            time.sleep(1)
            continue
        finally:
            sys.stdout = out
        if link.fs_stat(target).size == len(data):
            sent += len(data)
            break
        print(f"{name}: wrong size on the badge", flush=True)
    else:
        bad += 1
    if i % 40 == 0:
        print(f"{i + 1}/{len(names)} files, {sent / 1024 / (time.time() - start):.0f} KB/s", flush=True)
print(f"done: {len(names)} files, {sent} bytes sent in {time.time() - start:.0f} s, {bad} failed")
sys.exit(bad != 0)
