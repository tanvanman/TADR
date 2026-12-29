"""Build the drawn-move tests with g++, or MSVC found by vswhere (32-bit, like tdraw.dll)."""
from pathlib import Path
import os
import shutil
import subprocess

_msvc_env = None


def pick(name):
    if name == 'auto':
        return 'gcc' if shutil.which('g++') else 'msvc'
    return name


def _vcvars():
    vswhere = Path(os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)')) / \
        'Microsoft Visual Studio' / 'Installer' / 'vswhere.exe'
    if not vswhere.exists():
        raise SystemExit('MSVC not found: vswhere.exe is missing (install Visual Studio C++ tools or use --compiler gcc)')
    out = subprocess.run([str(vswhere), '-latest', '-products', '*', '-requires',
                          'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
                          '-property', 'installationPath'],
                         capture_output=True, text=True, check=True).stdout.strip().splitlines()
    if not out:
        raise SystemExit('MSVC not found: no Visual Studio with the C++ x86 tools')
    bat = Path(out[0]) / 'VC' / 'Auxiliary' / 'Build' / 'vcvars32.bat'
    if not bat.exists():
        raise SystemExit(f'MSVC not found: {bat} is missing')
    return bat


def msvc_env():
    global _msvc_env
    if _msvc_env is None:
        bat = _vcvars()
        dump = subprocess.run(f'"{bat}" >nul && set', shell=True, capture_output=True,
                              text=True, check=True).stdout
        env = {}
        for line in dump.splitlines():
            key, sep, value = line.partition('=')
            if sep:
                env[key] = value
        _msvc_env = env
    return _msvc_env


def cl():
    env = msvc_env()
    found = shutil.which('cl', path=env.get('PATH') or env.get('Path'))
    if not found:
        raise SystemExit('MSVC not found: cl.exe is not on the vcvars32 PATH')
    return found


def exe(path):
    path = Path(path)
    return path.with_suffix('.exe') if os.name == 'nt' else path


def compile(compiler, source, output, includes=(), defines=(), debug=True, optimize=False,
            sanitize=True, quiet=True):
    """Build one test program. Returns the executable path."""
    output = exe(output)
    if compiler == 'gcc':
        cmd = ['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-g', '-pthread']
        cmd += ['-O2'] if optimize else []
        cmd += ['-fsanitize=address,undefined'] if sanitize else []
        for d in defines:
            cmd.append('-D' + d)
        for i in includes:
            cmd += ['-I', str(i)]
        cmd += [str(source), '-o', str(output)]
        subprocess.run(cmd, check=True)
        return output
    # Asserts stay on in every variant; debug variants add run-time checks.
    cmd = [cl(), '/nologo', '/std:c++17', '/EHsc', '/W3', '/WX', '/utf-8', '/Zi',
           '/Fd' + str(output.with_suffix('.pdb')), '/Fo' + str(output.with_suffix('.obj'))]
    if optimize:
        cmd += ['/O2', '/MT']
    else:
        # /MTd defines _DEBUG, enabling debug-only code: only for _DEBUG variants.
        cmd += ['/Od', '/RTC1', '/MTd' if '_DEBUG' in defines else '/MT']
    for d in defines:
        cmd.append('/D' + d)
    for i in includes:
        cmd.append('/I' + str(i))
    # Keep unreferenced functions so binary-marker checks match the g++ build.
    cmd += [str(source), '/Fe' + str(output), '/link', '/OPT:NOREF', '/INCREMENTAL:NO']
    result = subprocess.run(cmd, env=msvc_env(), capture_output=True, text=True)
    if result.returncode != 0:
        print(result.stdout)
        print(result.stderr)
        raise subprocess.CalledProcessError(result.returncode, cmd)
    return output
