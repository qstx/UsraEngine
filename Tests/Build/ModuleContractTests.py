"""Configure small real targets, checking both diagnostics and repeatable generation."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--scratch', type=Path, required=True)
    parser.add_argument('--cmake', required=True)
    parser.add_argument('--generator', required=True)
    args = parser.parse_args()
    source = args.scratch.resolve() / 'Source'
    build = args.scratch.resolve() / 'Build'
    engine = Path(__file__).resolve().parents[2]
    for directory in ('Tools', 'Tests', 'Base', 'Consumer', 'Private'):
        (source / directory).mkdir(parents=True, exist_ok=True)
    shutil.copyfile(engine / 'Tools/CheckModules.py', source / 'Tools/CheckModules.py')
    (source / 'Tests/CMakeLists.txt').write_text('add_library(Fixture INTERFACE)\n', encoding='utf-8')
    (source / 'Base/Base.hpp').write_text('#pragma once\n', encoding='utf-8')
    (source / 'Base/Base.cpp').write_text('#include <Base.hpp>\n', encoding='utf-8')
    (source / 'Consumer/Api.hpp').write_text('#include <Base.hpp>\n', encoding='utf-8')
    (source / 'Consumer/Api.cpp').write_text('#include <Api.hpp>\n', encoding='utf-8')
    prefix = f"""cmake_minimum_required(VERSION 4.4.5)
project(ContractProbe LANGUAGES CXX)
set(URSA_SOURCE_ROOT "${{CMAKE_CURRENT_SOURCE_DIR}}")
set(URSA_BINARY_ROOT "${{CMAKE_CURRENT_BINARY_DIR}}")
include("{engine.as_posix()}/CMake/SourceGroups.cmake")
include("{engine.as_posix()}/CMake/Modules.cmake")
add_subdirectory(Tests)
"""
    base = 'ursa_module(Base TYPE STATIC LAYER Core ALIAS Probe::Base FOLDER Base DIRECTORIES Base OUTPUT out PUBLIC_INCLUDES Base'
    consumer = 'ursa_module(Consumer TYPE STATIC LAYER Engine FOLDER Consumer DIRECTORIES Consumer OUTPUT out PUBLIC_INCLUDES Consumer'
    valid = base + ')\n' + consumer + ' PUBLIC Probe::Base)\n'

    def configure(body, diagnostic=None):
        (source / 'CMakeLists.txt').write_text(prefix + body + '\nursa_validate_modules()\n', encoding='utf-8')
        result = subprocess.run([args.cmake, '-S', source, '-B', build, '-G', args.generator,
                                 '-A', 'x64', '-T', 'v145', f'-DURSA_WORKSPACE_PYTHON={sys.executable}'],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding='utf-8', errors='replace')
        if diagnostic:
            if result.returncode == 0 or diagnostic not in result.stdout:
                raise AssertionError(f'Expected {diagnostic}:\n{result.stdout}')
        elif result.returncode:
            raise AssertionError(result.stdout)
        return (build / 'UrsaModules.tsv').read_bytes()

    reference = configure(valid)
    configure(valid + 'add_library(Bypass STATIC Base/Base.cpp)', 'Missing module declaration')
    configure(valid + base + ')', 'Duplicate module')
    configure(valid + 'target_include_directories(Base PUBLIC Consumer)', 'Undeclared INCLUDE_DIRECTORIES')
    configure(valid.replace('PUBLIC Probe::Base', 'PRIVATE Absent'), 'Missing dependency')
    configure(valid.replace('PUBLIC Probe::Base', 'PRIVATE Probe::Base'), 'Undeclared header')
    configure(valid.replace('PUBLIC Probe::Base', 'PRIVATE_INCLUDES Base'), 'Undeclared header')
    configure(valid.replace('PUBLIC_INCLUDES Base', 'PRIVATE_INCLUDES Base'), 'Undeclared header')
    configure(valid.replace('PUBLIC Probe::Base', 'PUBLIC Probe::Base PRIVATE Fixture'), 'Test dependency')
    configure(base + ' PRIVATE Consumer)\n' + consumer + ')', 'Reverse dependency')
    configure(base + ' PRIVATE Consumer)\n' + consumer + ' PUBLIC Probe::Base)', 'Dependency cycle')
    configure(valid.replace('DIRECTORIES Consumer', 'DIRECTORIES Consumer SOURCES Base/Base.cpp'), 'Duplicate source')
    for owner, dependency in (('Assets', 'Rhi'), ('Assets', 'Rendering'), ('Assets', 'Physics'),
                              ('Physics', 'Rendering'), ('Rendering', 'Physics'), ('Window', 'Vfs'),
                              ('Engine', 'Host'), ('Developer', 'Editor'), ('Editor', 'Program')):
        configure(valid.replace('LAYER Core', 'LAYER ' + dependency).replace('LAYER Engine', 'LAYER ' + owner),
                  'Reverse dependency')
    configure(valid.replace('LAYER Core', 'LAYER Host').replace('LAYER Engine', 'LAYER Developer'),
              'Private dependency exported')
    backend = 'add_library(UrsaImGui INTERFACE IMPORTED)\n'
    configure(backend + valid.replace('PUBLIC Probe::Base', 'PUBLIC Probe::Base UrsaImGui'),
              'Private backend exported')
    configure(backend + valid.replace('LAYER Engine', 'LAYER Developer').replace(
        'PUBLIC Probe::Base', 'PUBLIC Probe::Base PRIVATE UrsaImGui'), 'Developer UI dependency')
    header = source / 'Consumer/Api.hpp'
    original = header.read_text(encoding='utf-8')
    for include in ('imgui.h', 'vulkan/vulkan.h', 'Jolt/Jolt.h', 'assimp/scene.h'):
        header.write_text(f'#include <{include}>\n', encoding='utf-8')
        configure(valid, 'Private backend header')
    header.write_text('struct ImGuiContext;\n', encoding='utf-8')
    configure(valid, 'Private backend type')
    header.write_text(original, encoding='utf-8')
    if reference != configure(valid):
        raise AssertionError('Reconfiguration changed the production graph')


if __name__ == '__main__':
    main()
