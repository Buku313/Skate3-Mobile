#!/usr/bin/env python3
"""Deterministically trace the supplied monochrome icons, without redrawing them.

Requires ImageMagick and Potrace. Original JPEGs stay in artwork/touch/source.
SVGs are editable masters; Android receives transparent VectorDrawables.
"""
from pathlib import Path
import re
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / 'artwork/touch/source'
SVG = ROOT / 'artwork/touch/vector'
ANDROID = ROOT / 'android/app/src/main/res/drawable'
BUTTONS = ('b', 'back', 'x', 'a', 'both_triggers', 'y', 'start', 'lb', 'rt', 'lt')
NS = {'svg': 'http://www.w3.org/2000/svg'}
SVG.mkdir(parents=True, exist_ok=True)
ANDROID.mkdir(parents=True, exist_ok=True)

with tempfile.TemporaryDirectory(prefix='skate3-touch-trace-') as temporary:
    for name in BUTTONS:
        pbm = Path(temporary) / (name + '.pbm')
        target = SVG / (name + '.svg')
        subprocess.run(['magick', str(SOURCE / (name + '.jpg')), '-colorspace', 'Gray',
                        '-threshold', '48%', '-negate', str(pbm)], check=True)
        subprocess.run(['potrace', str(pbm), '--svg', '--color', '#ffffff',
                        '--turdsize', '3', '--alphamax', '1', '--opttolerance', '.2',
                        '--output', str(target)], check=True)
        image = ET.parse(target).getroot()
        _, _, width, height = image.attrib['viewBox'].split()
        group = image.find('svg:g', NS)
        assert group is not None
        transform = group.attrib['transform']
        values = re.fullmatch(r'translate\(0(?:\.0+)?,([0-9.]+)\) scale\(([0-9.]+),(-[0-9.]+)\)', transform)
        assert values, transform
        translate_y, scale_x, scale_y = values.groups()
        paths = group.findall('svg:path', NS)
        assert paths
        # Potrace uses a bottom-left origin. Preserve its transform exactly.
        lines = ['<?xml version="1.0" encoding="utf-8"?>',
                 '<!-- Artwork: u/antideodorant (Reddit). See artwork/touch/README.md. -->',
                 '<vector xmlns:android="http://schemas.android.com/apk/res/android"',
                 f'    android:width="{width}dp" android:height="{height}dp"',
                 f'    android:viewportWidth="{width}" android:viewportHeight="{height}">',
                 f'  <group android:translateY="{translate_y}" android:scaleX="{scale_x}" android:scaleY="{scale_y}">']
        for path in paths:
            data = ' '.join(path.attrib['d'].split())
            lines.append(f'    <path android:fillColor="#FFFFFFFF" android:fillType="nonZero" android:pathData="{data}" />')
        lines.extend(['  </group>', '</vector>', ''])
        (ANDROID / ('touch_art_' + name + '.xml')).write_text('\n'.join(lines))
        print(f'{name}: {width}x{height}, {len(paths)} paths')
