#!/usr/bin/env python3
"""Índice das coletas brutas do app (docs/logs/coletas-odin/*.txt): lê cada log e escreve INDICE.csv ao lado.

Os campos vêm do próprio log, não de anotação manual:
- arquivo, versão do app e versionCode, aparelho e Android (a primeira linha); a frequência da tela no início (o primeiro
  `[pace] display vsync`);
- hora de início (o carimbo da primeira linha);
- driver carregado e os 8 primeiros caracteres do sha256 do ELF (`[vk] driver file ...`);
- a linha `[diag] run:` (LRZ, resolução interna, geração de quadros, taxa), a duração da medição e o A/B, quando houve;
  a taxa "40 / 45" pelas linhas `[vk] Frame rate 40 / 45` (a linha run dizia "auto" para ela até 20/12) e a taxa que o
  ritmo aplicou por último (`[pace] frame rate set to`);
- o resumo: quadros reais por segundo, tempo da tela (p50 / p95 / p99), GPU por quadro real, clock médio da GPU e a
  temperatura do SoC.

Uso: python3 tools/coletas_indice.py [pasta]   (padrão: docs/logs/coletas-odin)
"""
import csv
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
DIR = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / 'docs/logs/coletas-odin'


def first(pat, text, group=1, default=''):
    m = re.search(pat, text, re.M)
    return m.group(group) if m else default


rows = []
for f in sorted(DIR.glob('*.txt')):
    t = f.read_text(errors='replace')
    head = t.split('\n', 1)[0]
    run = first(r'\[diag\] run: (.*)$', t)
    summ = first(r'\[diag\] summary: (.*)$', t)
    rows.append({
        'arquivo': f.name,
        'inicio': first(r'^(\d\d:\d\d:\d\d)', head),
        'app': first(r'BOTWRecompAndroid (\S+)', head),
        'versionCode': first(r'versionCode (\d+)', head),
        'aparelho': first(r'\), ([^,]+), Android', head),
        'android': first(r', (Android [^)]*\))', head),
        'driver': first(r'\[vk\] driver file .*/drivers/([^/]+)/', t) or first(r'run: driver (\S+)', t),
        'driver_sha256': first(r'\[vk\] driver file .*sha256 ([0-9a-f]{8})', t),
        # (the screen's refresh when the app started, from the first vsync measured: 120 Hz on 13-14/12, 60 Hz from 19/12)
        'tela_inicio_hz': (lambda v: f'{1000 / float(v):.0f}' if v else '')(first(r'\[pace\] display vsync ([\d.]+) ms', t)),
        'medicao_s': first(r'performance diagnosis: (\d+) s', t),
        'lrz': first(r'LRZ (\w+)', run),
        'resolucao': first(r'internal resolution ([^|]+?) \|', run),
        'geracao_quadros': first(r'frame generation ([^|]+?) \|', run),
        # (the run line read "auto" for 40 / 45, 20 and 120 before 2026-12-20: the 40 / 45 lines and the rate the
        # pacing set, from the log itself)
        'taxa': '40 / 45' if '[vk] Frame rate 40 / 45' in t else first(r'frame rate ([^|]+?) \|', run),
        'taxa_aplicada_fps': (re.findall(r'\[pace\] frame rate set to (\d+) fps', t) or [''])[-1],
        'ab': first(r'\[diag\] -- A/B: (.*)$', t),
        'reais_por_s': first(r'^([\d.]+) real frames a second', summ),
        'tela_p50_ms': first(r'screen p50 ([\d.]+)', summ),
        'tela_p95_ms': first(r'p95 ([\d.]+)', summ),
        'tela_p99_ms': first(r'p99 ([\d.]+)', summ),
        'gpu_ms_por_quadro_real': first(r'GPU ([\d.]+) ms per real frame', summ),
        'gpu_mhz_media': first(r'\| GPU (\d+) MHz', summ),
        'soc_c': first(r'SoC ([\d-]+) C', summ),
    })

out = DIR / 'INDICE.csv'
with out.open('w', newline='') as fh:
    w = csv.DictWriter(fh, fieldnames=list(rows[0].keys()))
    w.writeheader()
    w.writerows(rows)
print(f'{len(rows)} coletas -> {out}')
