#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Turn a saved configuration page into the POST body a browser would send.

    curl -s http://<device>/ > form.html        # needs access, see docs/agents/development.md
    scripts/web_form.py form.html > body.txt
    curl -X POST --data-binary @body.txt -H 'Origin: http://<device>' http://<device>/save

Password fields stay empty, so the device keeps its stored secrets. The body has no
trailing newline (a browser sends none; a stray one breaks the last field).
"""
import html
import re
import sys
import urllib.parse


def form_fields(page):
    fields = {}
    for m in re.finditer(r"<input ([^>]*)>", page):
        attrs = m.group(1)
        name = re.search(r"name=(\w+)", attrs)
        if not name or name.group(1) == "_t":  # tab radio buttons
            continue
        val = re.search(r'value=("([^"]*)"|([^ >]+))', attrs)
        value = (val.group(2) if val.group(2) is not None else val.group(3)) if val else ""
        fields[name.group(1)] = "" if "type=password" in attrs else html.unescape(value)
    for m in re.finditer(r"<select name=(\w+)>(.*?)</select>", page):
        sel = re.search(r"<option selected>(\w+)", m.group(2))
        fields[m.group(1)] = sel.group(1) if sel else ""
    return fields


if __name__ == "__main__":
    with open(sys.argv[1], encoding="utf-8") as f:
        sys.stdout.write(urllib.parse.urlencode(form_fields(f.read())))
