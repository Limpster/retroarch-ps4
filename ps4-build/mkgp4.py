"""Print a gp4 project for every file below the current directory.
Unlike create-gp4 this copes with spaces in file names."""
import os, sys, time
from xml.sax.saxutils import quoteattr as q
files = sorted(os.path.relpath(os.path.join(d, f), '.') for d, _, fs in os.walk('.') for f in fs)

def dirs(path, ind):
    for e in sorted(os.scandir(path), key=lambda e: e.name):
        if e.is_dir():
            print(f'{ind}<dir targ_name={q(e.name)}>'); dirs(e.path, ind + '\t'); print(f'{ind}</dir>')

print(f'''<?xml version="1.0"?>
<psproject xmlns:xsd="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" fmt="gp4" version="1000">
\t<volume>
\t\t<volume_type>pkg_ps4_app</volume_type>
\t\t<volume_id>PS4VOLUME</volume_id>
\t\t<volume_ts>{time.strftime("%Y-%m-%d %H:%M:%S")}</volume_ts>
\t\t<package content_id={q(sys.argv[1])} passcode="{"0"*32}" storage_type="digital50" app_type="full" />
\t\t<chunk_info chunk_count="1" scenario_count="1">
\t\t\t<chunks><chunk id="0" layer_no="0" label="Chunk #0" /></chunks>
\t\t\t<scenarios default_id="0"><scenario id="0" type="sp" initial_chunk_count="1" label="Scenario #0">0</scenario></scenarios>
\t\t</chunk_info>
\t</volume>
\t<files img_no="0">''')
for f in files:
    print(f'\t\t<file targ_path={q(f)} orig_path={q(f)} />')
print('\t</files>\n\t<rootdir>'); dirs('.', '\t\t'); print('\t</rootdir>\n</psproject>')
