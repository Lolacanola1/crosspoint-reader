"""Build XT-EZ's offline US English dictionary (StarDict) from WordNet 3.0.

WordNet is Princeton University's lexical database of American English,
free to use and redistribute under the WordNet 3.0 license (reproduced in
the dictionary's description). This script turns its database files into
the StarDict format CrossPoint reads from /dictionaries:

  WordNet-US/wordnet.ifo      metadata
  WordNet-US/wordnet.idx      sorted headwords -> (offset, size)
  WordNet-US/wordnet.dict.dz  definitions as simple HTML, dictzip-compressed
  WordNet-US/wordnet.syn      irregular forms (ran -> run, mice -> mouse)

Usage:  python tools/xtez/make_dictionary.py <wordnet.zip | wordnet dir> <out dir>
(wordnet.zip is NLTK's packaging of the WordNet 3.0 database.)
"""
import html
import io
import struct
import sys
import zipfile
import zlib
from collections import defaultdict
from pathlib import Path

POS = [("noun", "noun"), ("verb", "verb"), ("adj", "adjective"), ("adv", "adverb")]
POS_ORDER = {"n": 0, "v": 1, "a": 2, "s": 2, "r": 3}
POS_NAME = {"n": "noun", "v": "verb", "a": "adjective", "s": "adjective", "r": "adverb"}
EXC = {"noun": "noun.exc", "verb": "verb.exc", "adj": "adj.exc", "adv": "adv.exc"}
CHUNK = 58315  # dictzip's standard chunk length

LICENSE = (
    "WordNet 3.0 Copyright 2006 by Princeton University. All rights reserved. "
    "THIS SOFTWARE AND DATABASE IS PROVIDED \"AS IS\" AND PRINCETON UNIVERSITY MAKES NO "
    "REPRESENTATIONS OR WARRANTIES, EXPRESS OR IMPLIED. Permission to use, copy, modify and "
    "distribute this software and database and its documentation for any purpose and without "
    "fee or royalty is hereby granted, provided that you agree to comply with the copyright "
    "notice and statements, including the disclaimer, and that the same appear on ALL copies. "
    "The name of Princeton University or Princeton may not be used in advertising or publicity "
    "pertaining to distribution of the software and/or database."
)


def reader(src):
    src = Path(src)
    if src.is_dir():
        return lambda name: (src / name).read_text(encoding="latin-1")
    z = zipfile.ZipFile(src)
    names = {Path(n).name: n for n in z.namelist()}
    return lambda name: z.read(names[name]).decode("latin-1")


def parse_data(text):
    """offset -> (pos, [words], gloss)"""
    out = {}
    for line in text.splitlines():
        if not line or line.startswith("  "):
            continue  # license header
        head, _, gloss = line.partition(" | ")
        f = head.split()
        offset, ss_type, w_cnt = f[0], f[2], int(f[3], 16)
        words = [f[4 + 2 * i].replace("_", " ") for i in range(w_cnt)]
        words = [w.split("(")[0] for w in words]  # strip adjective markers like (a)
        out[offset] = (ss_type, words, gloss.strip())
    return out


def parse_index(text):
    """lemma -> [synset offsets] in sense-frequency order"""
    out = {}
    for line in text.splitlines():
        if not line or line.startswith("  "):
            continue
        f = line.split()
        lemma, p_cnt = f[0], int(f[3])
        synset_cnt = int(f[2])
        offsets = f[6 + p_cnt:6 + p_cnt + synset_cnt]
        out[lemma.replace("_", " ")] = offsets
    return out


def split_gloss(gloss):
    """WordNet glosses: 'definition; "example"; "example"'."""
    parts = [p.strip() for p in gloss.split(";")]
    defs, examples = [], []
    for p in parts:
        if len(p) >= 2 and p.startswith('"'):
            examples.append(p.strip('"'))
        elif p:
            defs.append(p)
    return "; ".join(defs), examples


def entry_html(word, senses):
    """senses: list of (posname, gloss, synonyms) grouped by part of speech."""
    out = []
    by_pos = defaultdict(list)
    order = []
    for posname, gloss, syns in senses:
        if posname not in by_pos:
            order.append(posname)
        by_pos[posname].append((gloss, syns))
    for posname in order:
        out.append(f"<p><b><i>{posname}</i></b></p><ol>")
        for gloss, syns in by_pos[posname]:
            d, ex = split_gloss(gloss)
            item = html.escape(d)
            if ex:
                item += "<br/><i>" + html.escape("“" + ex[0] + "”") + "</i>"
            if syns:
                item += "<br/><small>Similar: " + html.escape(", ".join(syns[:6])) + "</small>"
            out.append(f"<li>{item}</li>")
        out.append("</ol>")
    return "".join(out)


def sort_key(word):
    b = word.encode("utf-8")
    return (bytes(c + 32 if 65 <= c <= 90 else c for c in b), b)


def dictzip(data):
    """gzip with dictzip's random-access ('RA') extra field."""
    comp = zlib.compressobj(9, zlib.DEFLATED, -15)
    sizes, body = [], io.BytesIO()
    for i in range(0, len(data), CHUNK):
        piece = comp.compress(data[i:i + CHUNK]) + comp.flush(zlib.Z_FULL_FLUSH)
        sizes.append(len(piece))
        body.write(piece)
    body.write(comp.flush(zlib.Z_FINISH))
    if len(sizes) > 32000 or max(sizes) > 0xFFFF:
        raise SystemExit("dictionary too large for one dictzip file")
    ra = struct.pack("<HHH", 1, CHUNK, len(sizes)) + b"".join(struct.pack("<H", s) for s in sizes)
    extra = b"RA" + struct.pack("<H", len(ra)) + ra
    header = b"\x1f\x8b\x08\x04" + struct.pack("<I", 0) + b"\x02\x03"  # mtime 0: reproducible
    header += struct.pack("<H", len(extra)) + extra
    trailer = struct.pack("<II", zlib.crc32(data) & 0xFFFFFFFF, len(data) & 0xFFFFFFFF)
    out = header + body.getvalue() + trailer
    # Self-check: whole-file gzip and per-chunk random access both round-trip.
    import gzip
    assert gzip.decompress(out) == data
    pos = len(header)
    for i, s in enumerate(sizes):
        d = zlib.decompressobj(-15)
        got = d.decompress(out[pos:pos + s])
        assert got == data[i * CHUNK:(i + 1) * CHUNK], f"chunk {i} mismatch"
        pos += s
    return out


def main(src, outdir):
    read = reader(src)
    synsets = {}
    for short, _ in POS:
        synsets.update({(short, k): v for k, v in parse_data(read("data." + short)).items()})
    entries = defaultdict(list)  # word -> [(posorder, rank, posname, gloss, syns)]
    for short, _ in POS:
        for lemma, offsets in parse_index(read("index." + short)).items():
            for rank, off in enumerate(offsets):
                ss_type, words, gloss = synsets[(short, off)]
                syns = [w for w in words if w.lower() != lemma.lower()]
                entries[lemma].append((POS_ORDER[ss_type], rank, POS_NAME[ss_type], gloss, syns))

    # Prefer the capitalised spelling WordNet uses for proper nouns as the shown headword.
    words = sorted(entries, key=sort_key)
    dict_bytes = io.BytesIO()
    idx = io.BytesIO()
    index_of = {}
    for i, w in enumerate(words):
        senses = sorted(entries[w], key=lambda s: (s[0], s[1]))
        body = entry_html(w, [(s[2], s[3], s[4]) for s in senses]).encode("utf-8")
        off = dict_bytes.tell()
        dict_bytes.write(body)
        idx.write(w.encode("utf-8") + b"\0" + struct.pack(">II", off, len(body)))
        index_of[w] = i

    # Irregular forms -> base word entry.
    syn_pairs = set()
    for short, _ in POS:
        for line in read(EXC[short]).splitlines():
            f = line.split()
            if len(f) < 2:
                continue
            form = f[0].replace("_", " ")
            for base in f[1:]:
                base = base.replace("_", " ")
                if base in index_of and form not in index_of:
                    syn_pairs.add((form, index_of[base]))
    syn = io.BytesIO()
    for form, i in sorted(syn_pairs, key=lambda p: (sort_key(p[0]), p[1])):
        syn.write(form.encode("utf-8") + b"\0" + struct.pack(">I", i))

    out = Path(outdir) / "WordNet-US"
    out.mkdir(parents=True, exist_ok=True)
    (out / "wordnet.idx").write_bytes(idx.getvalue())
    (out / "wordnet.syn").write_bytes(syn.getvalue())
    (out / "wordnet.dict.dz").write_bytes(dictzip(dict_bytes.getvalue()))
    ifo = [
        "StarDict's dict.ifo",
        "version=3.0.0",
        "bookname=WordNet (US English)",
        f"wordcount={len(words)}",
        f"synwordcount={len(syn_pairs)}",
        f"idxfilesize={idx.tell()}",
        "sametypesequence=h",
        "author=Princeton University",
        "website=https://wordnet.princeton.edu/",
        "description=" + LICENSE,
        "",
    ]
    (out / "wordnet.ifo").write_text("\n".join(ifo), encoding="utf-8", newline="\n")
    for p in sorted(out.iterdir()):
        print(f"{p.name}: {p.stat().st_size:,} bytes")
    print(f"{len(words):,} headwords, {len(syn_pairs):,} irregular forms, "
          f"{dict_bytes.tell():,} bytes of definitions")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
