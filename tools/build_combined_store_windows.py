"""Link the combined test ELF using the existing Windows LLVM 18 PS5 toolchain.

Build the Store first with build-store-windows.py --pkgmgr. This script requires
that pinned libsmb2 has been prepared/built and both web frontends are built.
It performs no console operations.
"""
from pathlib import Path
import argparse, hashlib, json, os, re, subprocess, sys
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--sdk', type=Path, required=True)
p.add_argument('--llvm', type=Path, required=True)
p.add_argument('--smb-library', type=Path, required=True)
p.add_argument('--node', type=Path, required=True)
a=p.parse_args()
root=Path(__file__).resolve().parent.parent
os.chdir(root)
sdk=a.sdk.resolve(); llvm=a.llvm.resolve(); smb=a.smb_library.resolve(); node=a.node.resolve()
target=sdk/'target'; homebrew=target/'user/homebrew'
out=root/'build/combined-store'; out.mkdir(parents=True, exist_ok=True)
store=root/'store/client/apps/native-store-client/build-store-windows'
launcher=store/'NativeStore.elf'
cache=(store/'CMakeCache.txt').read_text()
if 'HOMEBREW_TAB_PKGMGR_QUEUE:BOOL=ON' not in cache:
    raise SystemExit('Build NativeStore.elf with --pkgmgr before combining')
if not launcher.is_file() or not smb.is_file(): raise SystemExit('Missing built Store or pinned SMB library')
env=os.environ.copy()
env['PS5_PAYLOAD_SDK']=sdk.as_posix()
env['PATH']=os.pathsep.join([str(store/'inputs/host'), str(llvm), env['PATH']])
def run(*args): subprocess.run([str(x) for x in args], check=True, env=env)
for source,name in [('frontend/dist/index.html','index_html'),('frontend/dist/cache.appcache','cache_appcache'),
                    ('frontend/dist/favicon.svg','favicon_svg'),('frontend/dist/icon.png','icon_png'),
                    ('assets/param.json','param_json'),('assets/icon0.png','icon0_png')]:
    run(sys.executable,'tools/gen_assets.py', source, f'include/assets_{name}.h', name)
run(sys.executable,'tools/gen_store_admin_assets.py','store/backend/web','include/assets_store_admin.h')
run(node,'tools/gen_store_defaults.cjs','include/assets_store_defaults.h')
flags=['--target=x86_64-sie-ps5','-isysroot',sdk,'-isystem',target/'include',
       '-isystem',homebrew/'include','-fno-stack-protector','-fno-plt','-femulated-tls',
       '-fvisibility-nodllstorageclass=default','-Os','-Wall','-Wno-visibility',
       '-DPS5_BUILD','-D_BSD_SOURCE','-DSQLITE_OMIT_LOAD_EXTENSION','-DSQLITE_THREADSAFE=2',
       '-DSQLITE_OMIT_WAL','-DPKGMGR_STORE_UI','-DPKGMGR_COMBINED_STORE',
       '-ffunction-sections','-fdata-sections','-Iinclude','-Ideps/libsmb2/include','-Ideps/libsmb2/include/smb2']
libs=['-L'+str(target/'lib'),'-L'+str(homebrew/'lib'),'-lc','-lkernel_web',target/'lib/crt1.o',
      '-lSceLibcInternal','-lSceNet']
cc=llvm/'clang.exe'
run(cc,*flags,'-Wl,--gc-sections','-Wl,-e,pkgmgr_install_entry','-fno-builtin','-o','build/install-helper.elf',
    'src/install_helper.c','src/install_ipc.c','src/install_native_status.c','src/install_helper_boot.c','src/install_helper_entry.S',
    '-lpthread','-ldl','-lSceUserService','-lSceSystemService','-lSceNetCtl',*libs)
run(llvm/'llvm-strip.exe', 'build/install-helper.elf')
imports=subprocess.check_output([str(llvm/'llvm-readelf.exe'), '--dyn-syms', 'build/install-helper.elf'], text=True)
if re.search(r'UND\s+(?:sceAppInstUtilAppInstallAll|getppid|_exit)(?:\s|$)', imports):
    raise SystemExit('Unneeded import must not be a helper startup dependency')
needed=subprocess.check_output([str(llvm/'llvm-readelf.exe'), '--needed-libs', 'build/install-helper.elf'], text=True)
if 'libSceAppInstUtil.sprx' in needed:
    raise SystemExit('AppInstUtil must load after helper IPC/watchdog startup')
blob=out/'store_blob.S'
run(sys.executable,'tools/gen_store_runtime_blob.py',launcher,blob)
make=(root/'Makefile').read_text().replace('\\\n',' ')
sources=[]
for var in ('SRCS','SRCS_WS','SRCS_INSTALL_SERVICE','STORE_SRCS'):
    sources+=re.search(r'^'+var+r'\s*:=\s*(.*)$',make,re.M)[1].split()
sources += ['src/store_runtime.c',str(blob)]
objects=[]
for i,source in enumerate(sources):
    obj=out/(str(i)+'-'+Path(source).stem+'.o')
    run(cc,*flags,'-c',source,'-o',obj)
    objects.append(obj)
elf=out/'pkgmgr-store-13.60-test.elf'
# Response file keeps the Windows command below cmd.exe's argument limit.
def quote(x): return '"'+str(x).replace('\\','/').replace('"','\\"')+'"'
link=[*flags,'-Wl,--gc-sections','-Wl,--build-id=none','-o',elf,*objects,smb,
      '-lmicrohttpd','-ljansson','-lsodium','-lpthread','-ldl','-lSceNetCtl','-lSceUserService',
      '-lSceSystemService','-lSceAppInstUtil',*libs]
rsp=out/'link.rsp'; rsp.write_text('\n'.join(quote(x) for x in link))
run(cc,'@'+str(rsp))
run(llvm/'llvm-strip.exe',elf)
manifest={'profile':'pkgmgr-native-store-test','firmwareTestTarget':'13.60','consoleTested':False,
          'sha256':hashlib.sha256(elf.read_bytes()).hexdigest(),'bytes':elf.stat().st_size,
          'embeddedStoreSha256':hashlib.sha256(launcher.read_bytes()).hexdigest(),
          'libsmb2Sha256':hashlib.sha256(smb.read_bytes()).hexdigest()}
(out/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
print('Combined test ELF:',elf)
print('SHA-256:',manifest['sha256'])
