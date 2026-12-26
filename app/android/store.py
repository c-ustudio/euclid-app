#!/usr/bin/env python3
"""The Google Play version of the project, made from Euclid.jucer each time (build-store.sh): the same app and the same
version code, for Android 16, with 16 KB pages and without Ableton Link.
    store.py <app folder> <folder to make it in, two below the app's>"""
import re, sys
import xml.etree.ElementTree as ET
from pathlib import Path

SDK, GRADLE, PLUGIN = '36', '8.11.1', '8.10.1'      # Android 16, and what builds for it (with JDK 17)
UP = '../../'                                       # from the new project's folder to the app's

def main(app, out):
    out.mkdir(parents=True, exist_ok=True)
    tree = ET.parse(app / 'Euclid.jucer'); root = tree.getroot()
    root.set('defines', root.get('defines') + '\nEUCLID_LINK=0')

    # About without Link, and without the licence of what only Link uses (Asio's)
    text = (app / 'Resources/credits.txt').read_text(encoding='utf-8')
    parts = re.split(r'(?m)^(?=# )', text)
    kept = [p for p in parts if not p.startswith(('# Ableton Link', '# Boost Software License'))]
    assert len(parts) - len(kept) == 2, 'credits.txt has other parts than expected'
    text = ''.join(kept)
    assert not re.search(r'\b(ableton|asio|boost)\b', text, re.I), 'Link is still named in About'
    (out / 'credits.txt').write_text(text, encoding='utf-8')

    for f in root.iter('FILE'):
        f.set('file', 'credits.txt' if f.get('file') == 'Resources/credits.txt' else UP + f.get('file'))
    for m in root.iter('MODULEPATH'): m.set('path', UP + m.get('path'))

    a = root.find('EXPORTFORMATS/ANDROIDSTUDIO')
    a.set('targetFolder', 'Android')
    a.set('androidTargetSDK', SDK); a.set('gradleVersion', GRADLE)
    a.set('gradleWrapperVersion', PLUGIN)            # (the Projucer's old name for the Android plugin's version)
    a.set('extraLinkerFlags', '-Wl,-z,max-page-size=16384')
    for k in ('androidAdditionalJavaFolders', 'androidAdditionalResourceFolders'): a.set(k, UP + a.get(k))
    for k in ('androidKeyStore', 'androidKeyStorePass', 'androidKeyAlias', 'androidKeyAliasPass'): a.attrib.pop(k, None)
    x = a.get('androidManifestCustomXmlElements')
    for p in ('CHANGE_WIFI_MULTICAST_STATE',):   # what only Link needs
        gone = f'<uses-permission android:name="android.permission.{p}"/>'; assert gone in x, p; x = x.replace(gone, '')
    a.set('androidManifestCustomXmlElements', x)
    for c in a.iter('CONFIGURATION'):
        c.set('headerPath', '\n'.join('../' + h for h in c.get('headerPath').split('\n') if '/link/' not in h))
        c.set('libraryPath', '../' + c.get('libraryPath'))
    tree.write(out / 'EuclidStore.jucer', encoding='UTF-8', xml_declaration=True)
    print(a.get('androidVersionCode'))

main(Path(sys.argv[1]), Path(sys.argv[2]))
