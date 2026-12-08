"""Build the pinned upstream model with explicit NX500 1.28 native bindings."""
import io
import runpy
import shutil
import subprocess

from build import APP, ELFFile, ENV, HERE, STAGE, UPSTREAM, WORK, ZIG, put, replace_once

SOURCE = HERE/'portrait6'
CAPTURE = WORK/'factory-1.12/files/libcapture-fw-prod.so'
FACE = WORK/'factory-1.12/files/libface.so'
COMMAND = WORK/'nx500-upstream'
LOADER = WORK/'factory-1.12/files/ld-2.13.so'


def signatures():
    entries = ((APP,'ui_get',0x1ff988),(APP,'view_get',0x303e54),(APP,'preview_factory',0x2e7fa8),
               (CAPTURE,'capture_face',0x9cf5c),(CAPTURE,'capture_call',0x9cab0),(CAPTURE,'capture_luma',0x9db2c),
               (CAPTURE,'capture_chroma',0x9de08),(CAPTURE,'capture_resolver',0x25648),
               (FACE,'face_find',0x413e0),(FACE,'face_scan',0x4017c),(FACE,'face_enroll',0x3d5cc),
               (FACE,'face_resolver',0x3a3f4))
    records=[]
    for path,name,va in entries:
        contents=path.read_bytes()
        elf=ELFFile(io.BytesIO(contents))
        segment,=[s for s in elf.iter_segments() if s['p_type']=='PT_LOAD' and s['p_flags']==5 and
                  s['p_vaddr']<=va and va+16<=s['p_vaddr']+s['p_filesz']]
        off=va-segment['p_vaddr']+segment['p_offset']
        values=', '.join(f'0x{b:02x}' for b in contents[off:off+16])
        records.append(f'static const unsigned char oem_{name}[16] = {{{values}}};')
    return put(SOURCE/'oem_contract.h','\n'.join(records)+'\n')


def model_source():
    shutil.copytree(UPSTREAM,SOURCE,dirs_exist_ok=True)
    signatures()
    shutil.copyfile(HERE/'portrait_attach.c',SOURCE/'portrait_attach.c')
    shutil.copyfile(HERE/'focus_mode.h',SOURCE/'focus_mode.h')
    eye=SOURCE/'eye-af/src/eye-af.c'
    text=eye.read_text(encoding='utf-8')
    text=replace_once(text, 'static const char face_symbol[] = "_ZN20CFaceDetection_Linux13FaceDetectionEPhiiii";\n'
                            'static const char app_path[] = "/usr/apps/com.samsung.di-camera-app/bin/di-camera-app";\n',
                      'bool portrait_enabled(void);\nbool portrait_eye_enabled(void);\n'
                      'bool nxl_portrait_submitted(void);\nvoid portrait_progress(const char *);\n')
    text=text[:text.index('static bool from_library(')] + text[text.index('static void report('):]
    text=replace_once(text, '#ifdef NXL_PORTRAIT_RELEASE\n    (void)state;',
                           '#ifdef NXL_PORTRAIT_RELEASE\n    portrait_progress(state);')
    start=text.index('static bool resume_ready(')
    stop=text.index('static bool normal_face_af(',start)
    text=text[:start]+'''void portrait_bind_model(face_fn face, ui_get_fn get, face_meter_fn luma, face_meter_fn chroma)
{
    stock_face=face;
    ui_get=get;
    meter_luma=luma;
    meter_chroma=chroma;
}

'''+text[stop:]
    text=replace_once(text, '    if (!ui_get || ui_get(UI_FACE_DETECTION) != UI_FACE_NORMAL)',
                            '    if (!portrait_enabled() || !ui_get || ui_get(UI_FACE_DETECTION) != UI_FACE_NORMAL)')
    text=text.replace('nxl_stock_face','portrait_run')
    text=replace_once(text, '\n    __asm__("_ZN20CFaceDetection_Linux13FaceDetectionEPhiiii");', ';')
    text=replace_once(text, '    if (!stock_face)\n        stock_face = (face_fn)dlsym(RTLD_NEXT, face_symbol);\n'
                            '    if (!stock_face)\n        return -1;\n'
                            '    if (!ui_get && resume_ready())\n        bind_after_resume();\n'
                            '    if (!ui_get)\n        return stock_face(instance, image, width, height, tracking, orientation);\n', '')
    text=replace_once(text, 'const bool active_now = active && selection_enabled(published);',
                            'const bool active_now = active && portrait_enabled() && portrait_eye_enabled() && selection_enabled(published);')
    text=replace_once(text, '    if (!normal_face_af())\n        lose_eye(GATE, false);',
                           '    if (!portrait_eye_enabled() || !normal_face_af())\n        lose_eye(GATE, false);')
    text=replace_once(text, '    if (pending.result && !selection_enabled(published)) {',
                           '    if (pending.result && (!portrait_eye_enabled() || !normal_face_af() || !selection_enabled(published))) {')
    text=replace_once(text, '    if (!active) nxl_portrait_clear_recovery();',
                           '    static bool prior_eyes;\n'
                           '    const bool eyes=portrait_eye_enabled();\n'
                           '    const bool mode_changed=eyes!=prior_eyes;\n'
                           '    prior_eyes=eyes;\n'
                           '    if (!active || mode_changed) nxl_portrait_clear_recovery();')
    text=replace_once(text, '    private_frames++;',
                           '    private_frames++;\n    if (active && nxl_portrait_submitted())\n        portrait_progress("YUNET_FACE_USED");')
    put(eye,text)
    bridge=SOURCE/'portrait/native/face-bridge.c'
    text=bridge.read_text(encoding='utf-8')
    for name in ('find','scan'):
        text=text.replace(f'static _Thread_local {name}_fn original_{name};', f'static {name}_fn original_{name};')
    text=replace_once(text,'static _Thread_local enroll_fn enroll;', '''static enroll_fn enroll;

void portrait_bind_search(find_fn find, scan_fn scan, enroll_fn register_face)
{
    original_find=find;
    original_scan=scan;
    enroll=register_face;
}''')
    text=text.replace('nxl_portrait_find','portrait_find').replace('nxl_portrait_scan','portrait_scan')
    for symbol in ('_Z16sdic_fd_find_runPhiiii','_Z12sdic_fd_scanP7PYRAMIDP13DETECTOR_INFOP7SMyRectb'):
        text=replace_once(text,f'\n    __asm__("{symbol}");',';')
    text=replace_once(text, '    if (!original_find)\n        original_find = (find_fn)dlsym(RTLD_NEXT, "_Z16sdic_fd_find_runPhiiii");\n','')
    text=replace_once(text, '    if (!enroll)\n        enroll = (enroll_fn)dlsym(RTLD_NEXT, "_Z14sdic_fd_enrolliiiiii");\n','')
    text=replace_once(text, '        if (!original_scan)\n            original_scan = (scan_fn)dlsym(RTLD_NEXT,\n'
                           '                "_Z12sdic_fd_scanP7PYRAMIDP13DETECTOR_INFOP7SMyRectb");\n','')
    # Keep the OEM result pipeline on no-hit frames, while supplying zero
    # YuNet candidates to its scan callback.
    text=replace_once(text,'    bool replace_scan, enrolled, searched;','    bool replace_scan, enrolled, searched, submitted;')
    text=replace_once(text,'    scope.searched = false;','    scope.searched = false;\n    scope.submitted = false;')
    text=replace_once(text,'    scope.enrolled = true;','    scope.enrolled = true;\n    scope.submitted |= scope.box_count != 0;')
    text=replace_once(text,'    if (!scope.replace_scan) {\n',
                      '    if (!scope.replace_scan) {\n        if (scope.frame)\n            return 0;\n')
    text+='\nbool nxl_portrait_submitted(void)\n{\n    return scope.submitted;\n}\n'
    put(bridge,text)
    put(SOURCE/'portrait/native/exports.map','{ global: nx500_portrait6_set_mode; local: *; };\n')


def verify(target):
    image=ELFFile(io.BytesIO(target.read_bytes()))
    assert image['e_machine']=='EM_ARM' and image['e_type']=='ET_DYN' and image.elfclass==32
    assert not any(p['p_flags']&3==3 for p in image.iter_segments())
    tags={tag.entry.d_tag:tag.entry for tag in image.get_section_by_name('.dynamic').iter_tags()}
    assert 'DT_TEXTREL' not in tags and 'DT_HASH' in tags
    assert tags['DT_REL'].d_ptr+tags['DT_RELSZ'].d_val==tags['DT_JMPREL'].d_ptr
    assert {s.name for s in image.get_section_by_name('.dynsym').iter_symbols()
            if s['st_info'].bind=='STB_GLOBAL' and s['st_shndx']!='SHN_UNDEF'}=={'nx500_portrait6_set_mode'}
    providers = {path.name:path for path in (COMMAND/'stock-libs').glob('*.so.*')}
    providers['ld-linux.so.3']=LOADER
    needed={tag.needed for tag in image.get_section_by_name('.dynamic').iter_tags('DT_NEEDED')}
    assert needed<=providers.keys(),needed
    exported={}
    for name in needed|{'ld-linux.so.3'}:
        stock=ELFFile(io.BytesIO(providers[name].read_bytes()))
        versions={ver['vd_ndx']:next(group).name for ver,group in stock.get_section_by_name('.gnu.version_d').iter_versions()}
        versym=stock.get_section_by_name('.gnu.version')
        public=set()
        for idx,sym in enumerate(stock.get_section_by_name('.dynsym').iter_symbols()):
            if sym['st_shndx']=='SHN_UNDEF' or sym['st_info'].bind not in ('STB_GLOBAL','STB_WEAK') or \
                    sym['st_other'].visibility not in ('STV_DEFAULT','STV_PROTECTED'):
                continue
            ver=versym.get_symbol(idx)['ndx']
            if isinstance(ver,int):
                public.add((sym.name,versions[ver&0x7fff]))
            if ver=='VER_NDX_GLOBAL' or isinstance(ver,int) and not ver&0x8000:
                public.add((sym.name,None))
        exported[name]=public
    versions={item['vna_other']:(need.name,item.name)
              for need,entries in image.get_section_by_name('.gnu.version_r').iter_versions() for item in entries}
    versym=image.get_section_by_name('.gnu.version')
    missing=[]
    for idx,sym in enumerate(image.get_section_by_name('.dynsym').iter_symbols()):
        if not sym.name or sym['st_shndx']!='SHN_UNDEF' or sym['st_info'].bind!='STB_GLOBAL':
            continue
        ver=versym.get_symbol(idx)['ndx']
        if ver in ('VER_NDX_GLOBAL','VER_NDX_LOCAL'):
            found=any((sym.name,None) in symbols for symbols in exported.values())
        else:
            name,version=versions[ver]
            found=(sym.name,version) in exported.get(name,set())
        if not found:
            missing.append(sym.name)
    if missing:
        raise ValueError(f'Unresolved NX500 1.12 loader imports: {", ".join(missing)}')
    for name in ('.rel.dyn','.rel.plt'):
        for relocation in image.get_section_by_name(name).iter_relocations():
            offset=relocation.entry.r_offset
            assert any(p['p_type']=='PT_LOAD' and p['p_flags']&2 and
                       p['p_vaddr']<=offset<p['p_vaddr']+p['p_memsz'] for p in image.iter_segments())


def main():
    revision=subprocess.check_output(['git','-C',WORK/'noireschwarz','rev-parse','HEAD'],text=True).strip()
    assert revision=='4c3b82495a35e20d2190f51b7f5b8b8d2864c2ca'
    model_source()
    upstream=SOURCE/'build.py'
    text=upstream.read_text(encoding='utf-8')
    text=replace_once(text, '        ("eye-af",', '        ("attach", ROOT / "portrait_attach.c", []),\n        ("eye-af",')
    text=replace_once(text, 'env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str(cache / "zig-global"),\n'
                            '                   ZIG_LOCAL_CACHE_DIR=str(cache / "zig-local"), ZIG_LIB_DIR=str(zig.resolve().parent / "lib"))',
                      'env = dict(os.environ, ZIG_LIB_DIR=str(zig.resolve().parent / "lib"))')
    text=replace_once(text, '"-o", output, *objects, compiler_rt, *libs]',
                      f'"--no-undefined", "-Map=" + str(output.with_suffix(".map")), "-o", output, '
                      f'*objects, compiler_rt, *libs, Path({LOADER.as_posix()!r})]')
    put(upstream,text)
    target=STAGE/'portrait/nxl-portrait6.so'
    # Execute the pinned release's actual scalar/NEON compiler configuration.
    import os
    os.environ.update(ENV)
    runpy.run_path(str(upstream))['build'](ZIG,COMMAND/'stock-libs',COMMAND/'compiler-pic.a',target)
    verify(target)
    print('ARM Portrait6 full build',target.stat().st_size,flush=True)


if __name__=='__main__':
    main()
