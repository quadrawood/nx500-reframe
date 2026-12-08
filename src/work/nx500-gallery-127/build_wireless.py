"""Build the two-band gallery from the pinned NX LUT Lite 0.4.1 source."""
import hashlib
import io
import os
import shutil
import subprocess
import sys
import zipfile

from build_app import HERE, WORK, ZIG, replace_once, ELFFile


UPSTREAM=WORK/'noireschwarz/release/0.4.1/source'
INSTALL='/usr/lib/nx500-gallery'
PREFIX=HERE/'firmware-files'
ASSET='a85c2e3e6782eaa0b9d0400b554f3a42ab072fe98937a907e844ea0e94c13b39'
RADIO_TABLE='2c8ef0dd538d667af281312a8f6f2241de566bde59b97759f51f177c788789fe'


def fingerprint(data):
    value=2166136261
    for byte in data:
        value=((value ^ byte)*16777619)&0xffffffff
    return value


def update(path, *changes):
    text=path.read_text(encoding='utf-8')
    for before,after in changes:
        text=replace_once(text,before,after)
    path.write_bytes(text.encode('utf-8'))


def stock_library(path):
    name=path.rsplit('/',1)[-1]
    output=WORK/'factory-1.12/files'/name
    if not output.exists():
        subprocess.run([sys.executable,WORK/'nx500_rootfs.py',path],cwd=WORK.parent,check=True)
    return output


def build_panel(front, stage, env):
    src=front/'src'
    update(src/'menu_wifi.inc',
           ('WIFI_ENTRY_ALBUM_5G, WIFI_ENTRY_ALBUM_24G, WIFI_ENTRY_RVF, WIFI_ENTRY_COUNT, WIFI_NO_ENTRY=-1',
            'WIFI_ENTRY_ALBUM_5G, WIFI_ENTRY_ALBUM_24G, WIFI_ENTRY_COUNT, WIFI_ENTRY_RVF, WIFI_NO_ENTRY=-1'),
           (' [WIFI_ENTRY_RVF]={"2.4 GHz 圖傳","?view=rvf","rvf"},\n',''),
           ('wifi_choice=WIFI_ENTRY_ALBUM_5G;', 'wifi_choice=WIFI_ENTRY_ALBUM_24G;'),
           ('"5 GHz 相簿"','"5 GHz 相簿（僅 CN）"'),
           ('  else if(code==96)wifi_choose();','  else if(code==NXL_WIFI)wifi_close(0);\n  else if(code==96)wifi_choose();'),
           ('strcpy(notice,strstr(wifi_output,"SRW_BUSY")?',
            'strcpy(notice,strstr(wifi_output,"REGION_WIFI_BUSY")?"請關閉 Wi-Fi，重開機後再試":strstr(wifi_output,"REGION_")?"無線地區寫入失敗，請查看診斷":strstr(wifi_output,"HOTSPOT_STOCK_24_UNCONFIRMED")?"無法確認 2.4 GHz 頻道":strstr(wifi_output,"HOTSPOT_STOCK_WRONG_BAND")?"原廠熱點未使用 2.4 GHz":strstr(wifi_output,"ALBUM_WPA2_REQUIRED")?"請在原廠設定啟用 WPA2 熱點":strstr(wifi_output,"ALBUM_WEB_FAILED")?"相簿網頁啟動失敗":strstr(wifi_output,"SRW_BUSY")?'),
           ('{wifi_flow_ready=0;strcpy(notice,"連線已中斷，請按 Wi-Fi 停止");}',
            '{wifi_flow_ready=0;wifi_close(0);}'))
    update(src/'menu.c',
           ('int main(int argc,char **argv) {','int main(int argc,char **argv) {\n    if(argc!=2||strcmp(argv[1],"--wifi"))return 2;'),
           ('static void key(unsigned code,int value){',
            'static void key(unsigned code,int value){\n if(code<sizeof down && value>=0 && value<=2)wifi_key(code,value);\n return;'),
           ('    if(wifi_shortcut)wifi_open();', '    if(wifi_shortcut)wifi_open();\n    if(!wifi_visible){restore_and_close();return 1;}'),
           ('    if(!browser_save())fputs("UI_STATE_SAVE_FAILED\\n",stderr);',''))
    flags=[ZIG,'cc','-target','arm-linux-gnueabi.2.13','-mcpu=cortex_a9','-marm','-O0',
           '-fno-builtin','-fno-stack-protector','-fno-sanitize=all','-fPIC','-fomit-frame-pointer',
           '-fno-unwind-tables','-fno-asynchronous-unwind-tables','-D_TIME_BITS=32','-D_FILE_OFFSET_BITS=32','-I',front/'vendor']
    objects=[]
    for source in ('menu.c','crt0.S','uidiv.c'):
        obj=HERE/(source+'.o')
        subprocess.run([*flags,'-c',src/source,'-o',obj],env=env,check=True)
        objects.append(obj)
    libs=[stock_library('/lib/libc-2.13.so'),stock_library('/usr/lib/libX11.so.6.3.0'),
          stock_library('/usr/lib/libXtst.so.6.1.0')]
    subprocess.run([ZIG,'ld.lld','-m','armelf_linux_eabi','-e','_start','--strip-all','--hash-style=sysv',
                    '-T',UPSTREAM/'portrait6/eye-af/src/nx500-arm-reloc.ld',
                    '--dynamic-linker','/lib/ld-linux.so.3','-z','noexecstack','--allow-shlib-undefined',
                    '-o',stage/'bin/nxl-menu',*objects,*libs],env=env,check=True)


def build_services(src, stage, env):
    gallery=(HERE/'di-camera-app.126').read_bytes()
    contract=src/'wifi_hotspot_contract.h'
    update(contract,('0x24e04871u',f'0x{fingerprint(gallery):08x}u'))
    update(src/'wifi_radio/baseline.h',
        ('strcpy(trial.region,region);','if(strcmp(region,"CN"))return failed("REGION_NOT_CN");strcpy(trial.region,region);'))
    update(src/'wifi_radio/ap_width.h',
           ('static int ap_width_response(const unsigned char *p, size_t bytes)',
            'static int ap_album_frequency(int mhz)\n'
            '{\n    return mhz == NXL_AP_MHZ || mhz == 5220;\n}\n\n'
            'static int ap_width_response(const unsigned char *p, size_t bytes, int mhz)'),
           ('    return bytes >= 16 && ap_u16(p) == 0x80b0 && ap_u16(p + 2) == 16 &&\n'
            '        !ap_u16(p + 6) && !ap_u16(p + 8) && ap_u16(p + 10) == 0x012a &&\n'
            '        ap_u16(p + 12) == 2 && p[15] == 48 && (p[14] == 0x31 || p[14] == 0x39);',
            '    if (bytes < 16 || ap_u16(p) != 0x80b0 || ap_u16(p + 2) != 16 ||\n'
            '        ap_u16(p + 6) || ap_u16(p + 8) || ap_u16(p + 10) != 0x012a || ap_u16(p + 12) != 2)\n'
            '        return 0;\n'
            '    if (mhz == NXL_AP_MHZ)\n'
            '        return p[15] == 48 && (p[14] == 0x31 || p[14] == 0x39);\n'
            '    /* Same center channel 46, with the secondary channel above. */\n'
            '    return mhz == 5220 && p[15] == 44 && (p[14] == 0x11 || p[14] == 0x19);'),
           ('static int ap_read_width(void)', 'static int ap_read_width(int mhz)'),
           ('ap_width_response(reply, sizeof buffer - 19)', 'ap_width_response(reply, sizeof buffer - 19, mhz)'),
           ('static int ap_confirm_active(const char *mode)', 'static int ap_confirm_active(const char *mode, int mhz)'),
           ('    const char *const read_width[] = {RADIO_INSTALLED, "--read-width", NULL};',
            '    if (!ap_album_frequency(mhz))\n        return failed("AP_PROFILE_FREQUENCY_UNCONFIRMED");\n'
            '    const char *const read_width[] = {RADIO_INSTALLED,\n'
            '        mhz == NXL_AP_MHZ ? "--read-width" : "--read-width-44", NULL};'))
    update(src/'wifi_radio/radio_active.h',
           ('unsigned observations;int seen,', 'unsigned observations;int active_frequency,seen,'),
           ('if(mhz!=NXL_AP_MHZ){','if(!ap_album_frequency(mhz)||(r.seen&&mhz!=r.active_frequency)){'),
           ('if(!ap_confirm_active("ALBUM"))return 0;r.seen=1;',
            'if(!ap_confirm_active("ALBUM",mhz))return 0;r.active_frequency=mhz;r.seen=1;'))
    update(src/'wifi-radio.c',
           ('ap_confirm_active("RVF")', 'ap_confirm_active("RVF",NXL_AP_MHZ)'),
           ('if(trial.phase==P_ACTIVE&&!trial.ap_pending)return frequency_mhz("uap0")!=NXL_AP_MHZ;',
            'if(trial.phase==P_ACTIVE&&!trial.ap_pending){\n'
            '   int mhz=frequency_mhz("uap0");\n'
            '   return !ap_album_frequency(mhz)||!ap_read_width(mhz);\n'
            '  }'),
           ('if(argc==2&&!strcmp(argv[1],"--read-width"))return !ap_read_width();',
            'if(argc==2&&!strcmp(argv[1],"--read-width"))return !ap_read_width(NXL_AP_MHZ);\n'
            ' if(argc==2&&!strcmp(argv[1],"--read-width-44"))return !ap_read_width(5220);'))
    update(src/'wifi_hotspot.h',
           ('   if(!hot_snapshot(&t,1)||t.pid!=s.pid||t.tick!=s.tick){why="HOTSPOT_START_STATE_UNAVAILABLE";goto failed;}',
            '   int valid=hot_snapshot(&t,1);\n'
            '   if(t.pid!=s.pid||t.tick!=s.tick){why="HOTSPOT_CAMERA_CHANGED";goto failed;}\n'
            '   if(!valid){if(!strcmp(why,"STOPPED"))why="HOTSPOT_START_STATE_UNAVAILABLE";poll(NULL,0,200);continue;}'),
           (' why="HOTSPOT_START_PENDING";',
            ' if(!strcmp(why,"STOPPED"))why="HOTSPOT_START_PENDING";'))
    server=src/'wifi-server.c'
    update(server,
           (' unsigned long long deadline=monotime()+1800;\n do{\n  if(stopping',
            ' unsigned long long deadline=monotime()+5500;\n int mhz=0;\n do{\n  if(stopping'),
           ('  if(wifi_frequency_is_24ghz(wifi_frequency_mhz("uap0")))return 0;',
            '  mhz=wifi_frequency_mhz("uap0");\n  if(wifi_frequency_is_24ghz(mhz))return 0;'),
           (' why="HOTSPOT_STOCK_24_UNCONFIRMED";',
            ' why=mhz?"HOTSPOT_STOCK_WRONG_BAND":"HOTSPOT_STOCK_24_UNCONFIRMED";'),
           ('if(!ok||r.u.f.m<=0||r.u.f.e<0||r.u.f.e>9)return 0;int64_t hz=r.u.f.m;',
            'if(!ok||r.u.f.m<=0||r.u.f.e<0||r.u.f.e>9)return 0;\n'
            ' if(!r.u.f.e && r.u.f.m<=14) return r.u.f.m==14 ? 2484 : 2407+5*r.u.f.m;\n'
            ' int64_t hz=r.u.f.m;'),
           ('if(valid&&ap.ready){strcpy(out,ap.ip);return 1;}','if(valid&&ap.ready&&ap.owned&&ap.callback==0xc9194){strcpy(out,ap.ip);return 1;}'),
           (' return interface_ip("mlan0",out);',' return 0;'),
           (' if(!(original?interface_ip("uap0",bind_ip):wifi_ip(bind_ip)))',
            ' struct hot_state ap;\n if(!hot_snapshot(&ap,1)||!ap.ready||!ap.owned||ap.security!=1||ap.callback!=0xc9194){why="SECURED_OWNED_AP_REQUIRED";return 1;}\n if(!(original?interface_ip("uap0",bind_ip):wifi_ip(bind_ip)))'),
           (' unsigned long long check=0,frequency_check=0;',' unsigned long long check=0,frequency_check=0,deadline=monotime()+600000;'),
           ('while(ready&&!stopping){unsigned long long now=monotime();',
            'while(ready&&!stopping){unsigned long long now=monotime();if(now>=deadline){why="SESSION_EXPIRED";break;}'),
           (' if(argc==4&&!strcmp(argv[1],"--rvf-serve"))return rvf_serve(argv[2],argv[3]);',''),
           ('if(argc==2&&!strcmp(argv[1],"--connect"))rc=connection_settings();else if(argc==3&&!strcmp(argv[1],"--serve"))rc=serve(argv[2]);',
            f'if(argc==3&&!strcmp(argv[1],"--serve")&&!strcmp(argv[2],"{INSTALL}/wireless/web"))rc=serve(argv[2]);'))
    cc=[ZIG,'cc','-target','arm-linux.3.5-musleabi','-mcpu=cortex_a9','-O2','-static','-s']
    server_bin=stage/'bin/nxl-wifi-server'
    subprocess.run([*cc,server,'-o',server_bin],env=env,check=True)
    data=server_bin.read_bytes()
    update(src/'wifi_radio/trial-contract.h',('175396u,0xe5e49f07u',f'{len(data)}u,0x{fingerprint(data):08x}u'))
    subprocess.run([*cc,src/'wifi-radio.c','-o',stage/'bin/nxl-wifi-radio'],env=env,check=True)
    subprocess.run([*cc,'-Wall','-Wextra','-Werror',HERE/'region-cn.c','-o',stage/'bin/nxl-region-cn'],env=env,check=True)


def main():
    revision=subprocess.check_output(['git','-C',WORK/'noireschwarz','rev-parse','HEAD'],text=True).strip()
    assert revision=='4c3b82495a35e20d2190f51b7f5b8b8d2864c2ca'
    source=HERE/'source-build'
    for tree in ('base','core','common'):
        shutil.copytree(UPSTREAM/tree,source/tree,dirs_exist_ok=True)
    front=source/'base/nx-lut-lite'
    for path in (front/'src').rglob('*'):
        if path.suffix in ('.c','.h','.inc'):
            data=path.read_bytes()
            data=data.replace(b'/opt/usr/nx-lut-lite',INSTALL.encode('ascii')).replace(b'/tmp/nx-lut-lite',b'/tmp/nx500-gallery')
            path.write_bytes(data)
    for sub in ('bin','wireless/web'):
        (PREFIX/sub).mkdir(parents=True,exist_ok=True)
    env=dict(os.environ,ZIG_GLOBAL_CACHE_DIR=str(WORK/'nx500-upstream/zig-global'),
             ZIG_LOCAL_CACHE_DIR=str(HERE/'zig-local'))
    build_services(front/'src',PREFIX,env)
    prior=WORK/'nx500-gallery-126-cn/firmware-files/bin/nxl-menu'
    assert hashlib.sha256(prior.read_bytes()).hexdigest()=='681f84fa8a2fb7030eb48c1c514c0f6c94e97b7e1f1eb72d1f4af2ea1eaade19'
    shutil.copyfile(prior,PREFIX/'bin/nxl-menu')

    full=WORK/'nx500-gallery/full-archive.zip'
    assert hashlib.sha256(full.read_bytes()).hexdigest()==ASSET
    with zipfile.ZipFile(full) as archive:
        names=[n for n in archive.namelist() if n.endswith('/cfg80211-cn-low5g.ko')]
        assert len(names)==1,names
        table=archive.read(names[0])
    assert len(table)==208780 and hashlib.sha256(table).hexdigest()==RADIO_TABLE
    assert fingerprint(table)==0x546a33c5
    (PREFIX/'wireless/cfg80211-cn-low5g.ko').write_bytes(table)
    for name in ('index.html','app.js','extra.js'):
        shutil.copyfile(front/'wireless/web'/name,PREFIX/'wireless/web'/name)
    for name in ('open-gallery','wifi.sh'):
        (PREFIX/name).write_bytes((HERE/name).read_bytes().replace(b'\r\n',b'\n'))
    for path in sorted((PREFIX/'bin').iterdir()):
        elf=ELFFile(io.BytesIO(path.read_bytes()))
        assert elf['e_machine']=='EM_ARM' and elf['e_type']=='ET_EXEC'
        assert not any(p['p_type']=='PT_LOAD' and p['p_flags']&3==3 for p in elf.iter_segments())
        if path.name=='nxl-menu':
            tags={tag.entry.d_tag:tag.entry for tag in elf.get_section_by_name('.dynamic').iter_tags()}
            assert tags['DT_REL'].d_ptr+tags['DT_RELSZ'].d_val==tags['DT_JMPREL'].d_ptr
            assert 'DT_TEXTREL' not in tags
        print(f'{path.name} {path.stat().st_size} {hashlib.sha256(path.read_bytes()).hexdigest()}',flush=True)


if __name__=='__main__':
    main()
