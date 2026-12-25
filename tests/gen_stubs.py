#!/usr/bin/env python3
"""由 mingw 標頭檔產生 TSF 介面的空實作（一律回傳 E_NOTIMPL），供 host_test.cpp 繼承。"""
import re
import sys

NAMES = """ITfThreadMgr ITfKeystrokeMgr ITfSource ITfCompartmentMgr ITfCompartment ITfUIElementMgr ITfLangBarItemMgr
ITfContext ITfContextView ITfInsertAtSelection ITfContextComposition ITfRange ITfComposition""".split()
text = "".join(open(f"{sys.argv[1]}/{h}", encoding="latin-1").read() for h in ("msctf.h", "ctfutb.h"))
print("// 自動產生\n#pragma once")
for name in NAMES:
    body = re.search(r"MIDL_INTERFACE\([^)]*\)\s*%s : public IUnknown\s*\{(.*?)\n\};" % name, text, re.S).group(1)
    print(f"struct Stub_{name} : {name} {{")
    for m in re.finditer(r"virtual HRESULT STDMETHODCALLTYPE (\w+)\(\s*(.*?)\) = 0;", body, re.S):
        args = re.sub(r"\s+", " ", m.group(2))
        print(f"    HRESULT STDMETHODCALLTYPE {m.group(1)}({args}) override {{ return E_NOTIMPL; }}")
    print("};")
