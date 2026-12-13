#!/usr/bin/env python3
"""Rigenera lang.h dai file di testo it.json (riferimento) ed en.json.

Ogni chiave diventa S_<CHIAVE> in un enum; il gioco usa T(S_<CHIAVE>).
Il font del gioco ha solo ASCII maiuscolo (piu' 128 = grado, 129 = pallino):
niente accenti. Per aggiungere una lingua: un altro .json con le stesse chiavi
e una voce in LANGS.
"""
import json, os
HERE = os.path.dirname(os.path.abspath(__file__))
LANGS = ['it', 'en']          # l'ordine e' quello salvato (0 = italiano, 1 = inglese)
data = [json.load(open(os.path.join(HERE, l + '.json'), encoding='utf-8')) for l in LANGS]
keys = list(data[0])
for l, d in zip(LANGS, data):
    assert list(d) == keys, f'{l}.json: chiavi diverse da it.json'
    for k, v in d.items():
        assert all(32 <= ord(c) < 127 for c in v), f'{l}.json {k}: carattere fuori dal font'

def c(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'

out = ['/* generato da tools/lang/gen_lang.py: non modificare a mano */',
       '#define NLANG %d' % len(LANGS),
       'enum {'] + ['    S_%s,' % k.upper() for k in keys] + ['    S_COUNT', '};',
       'static const char *const STR[NLANG][S_COUNT] = {']
for l, d in zip(LANGS, data):
    out.append('    { /* %s */' % l)
    out += ['        %s,' % c(d[k]) for k in keys]
    out.append('    },')
out.append('};')
open(os.path.join(HERE, '..', '..', 'lang.h'), 'w', encoding='utf-8', newline='\n').write('\n'.join(out) + '\n')
print('lang.h scritto: %d testi x %d lingue' % (len(keys), len(LANGS)))
