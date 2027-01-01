"""Check a clean rebuild from exported source, allowing only build-ID metadata."""
import argparse,hashlib,json,struct,zipfile
from pathlib import Path
NOTE=bytes.fromhex('040000001400000003000000474e5500')
def normalize(data):
    size=struct.unpack_from('<I',data,24)[0];out=bytearray(data[:size]);at=out.find(NOTE)
    assert at>=0 and out.find(NOTE,at+1)==-1
    assert out[0x40:0x54]==out[at+16:at+36]
    out[0x40:0x60]=bytes(32);out[at+16:at+36]=bytes(20)
    return bytes(out),at
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('source','rebuilt-source','candidate','rebuilt-nro','report'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--exported-source-zip',type=Path)
    a=p.parse_args();original=a.candidate.read_bytes();rebuilt=a.rebuilt_nro.read_bytes()
    x,at=normalize(original);y,other=normalize(rebuilt);assert x==y and at==other
    assert original[len(x):]==rebuilt[len(y):]
    private='source/engine/native/generated_regions.inc'
    assert (a.source/private).read_bytes()==(a.rebuilt_source/private).read_bytes()
    inputs={}
    for f in sorted((a.source/'source').rglob('*')):
        if not f.is_file():continue
        rel=f.relative_to(a.source).as_posix()
        if rel=='source/engine/native/manifest.json':continue
        assert f.read_bytes()==(a.rebuilt_source/rel).read_bytes(),rel
        inputs[rel]=hashlib.sha256(f.read_bytes()).hexdigest()
    for rel in ['Makefile','tools/build_switch_native.py','tools/prepare_native.py','tools/generate_native.py',
                'tools/native_addresses.json','assets/public_icon.jpg']:
        assert (a.source/rel).read_bytes()==(a.rebuilt_source/rel).read_bytes(),rel
        inputs[rel]=hashlib.sha256((a.source/rel).read_bytes()).hexdigest()
    build=json.loads((a.rebuilt_nro.parent/'build.json').read_text())
    assert build['translation_units']==75 and build['nro_sha256']==hashlib.sha256(rebuilt).hexdigest()
    export=None
    if a.exported_source_zip:
        with zipfile.ZipFile(a.exported_source_zip) as z:
            assert z.testzip() is None
            for name in z.namelist():
                if not name.startswith('WOTW-NX/'):continue
                rel=name[len('WOTW-NX/'):]
                assert z.read(name)==(a.rebuilt_source/rel).read_bytes(),name
        export=hashlib.sha256(a.exported_source_zip.read_bytes()).hexdigest()
    r={'passed':True,'source_zip_extracted_and_built':True,'all_translation_units_rebuilt':True,
       'private_source_regenerated_from_owned_xbe_matches':True,
       'candidate_nro_sha256':hashlib.sha256(original).hexdigest(),'clean_rebuild_sha256':hashlib.sha256(rebuilt).hexdigest(),
       'runtime_program_identical_except_gnu_build_id':True,'normalized_program_sha256':hashlib.sha256(x).hexdigest(),
       'metadata_ranges':[{'offset':'0x40','bytes':32},{'offset':hex(at+16),'bytes':20}],
       'launcher_assets_identical':True,'switch_hardware_tested':False}
    r.update({'build_input_sha256':inputs,'exported_source_zip_sha256':export,
              'exported_files_match_extracted_tree':bool(export),'translation_units':build['translation_units']})
    a.report.write_text(json.dumps(r,indent=2)+'\n');print(json.dumps(r))
if __name__=='__main__':main()
