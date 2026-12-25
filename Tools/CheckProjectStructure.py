"""Check source membership, filters and references in a generated VS workspace."""

import argparse
import json
from pathlib import Path
import re
import xml.etree.ElementTree as ET

from CheckModules import check as check_modules
from ReadVisualStudioSolution import read_projects
from WorkspaceCommon import full_path, main_entry


def inside(path, root):
    return full_path(path).is_relative_to(full_path(root))


def check_products(projects, editor, developer, player):
    products = {
        'UrsaEditor': (editor, 'Programs'), 'UrsaEditorCore': (editor, 'Editor'),
        'UrsaScriptPlayer': (player, 'Programs'), 'UrsaDeveloper': (developer, 'Developer'),
        'UrsaScriptCompile': (developer, 'Programs'), 'UrsaAssetImport': (developer, 'Programs'),
        'UrsaPak': (True, 'Programs'), 'UrsaShaderImporter': (True, 'Programs'),
        'UrsaIdeBridge': (editor, 'Programs'), 'UrsaIdeNavigation': (editor, 'Developer'),
        'UrsaSceneAuthor': (editor, 'Programs'), 'UrsaCapture': (True, 'Programs'),
        'UrsaAssetMigrate': (developer, 'Programs'), 'UrsaMeshMigrate': (developer, 'Programs'),
        'UrsaPackaging': (True, 'Developer'), 'UrsaShaderTools': (True, 'Developer'),
        **{f'Ursa{name}': (True, 'Runtime') for name in
           ('Core', 'Window', 'Vfs', 'Rhi', 'Physics', 'Assets', 'Diagnostics', 'GuiBackend', 'Rendering')},
    }
    for name, (enabled, folder) in products.items():
        if (name in projects) != enabled:
            raise RuntimeError(f'Unexpected product selection: {name}, enabled={enabled}')
        if enabled and projects[name]['folder'] != folder:
            raise RuntimeError(f'Wrong product folder for {name}: expected {folder}')
    startup = 'UrsaEditor' if editor else 'UrsaScriptPlayer' if player else None
    if startup:
        node = projects[startup]['node']
        if node is not None and node.get('DefaultStartup') != 'true':
            raise RuntimeError(f'Wrong default startup project: expected {startup}')

    # Inspect generated references, including transitive links through static libraries.
    for name in ('UrsaScriptPlayer', 'UrsaDeveloper', 'UrsaAssetImport', 'UrsaScriptCompile',
                 'UrsaPak', 'UrsaAssetMigrate', 'UrsaMeshMigrate'):
        if name not in projects:
            continue
        xml = ET.parse(projects[name]['path'])
        refs = {Path(item.attrib['Include']).stem for item in xml.findall('.//{*}ProjectReference[@Include]')}
        forbidden = {'UrsaEditorCore', 'UrsaEditor', 'UrsaImGuizmo'}
        if name == 'UrsaScriptPlayer':
            forbidden.update(('UrsaDeveloper', 'assimp', 'UrsaManagedEditorAssembly', 'UrsaManagedScriptCatalog'))
        elif name != 'UrsaDeveloper' and developer and 'UrsaDeveloper' not in refs:
            raise RuntimeError(f'Missing Developer reference: {name}')
        if refs & forbidden:
            raise RuntimeError(f'Forbidden product reference: {name} -> {sorted(refs & forbidden)}')


def check(build_dir):
    source_root = full_path(Path(__file__).parent / '..')
    build_root = full_path(build_dir)
    cache = (build_root / 'CMakeCache.txt').read_text(encoding='utf-8-sig')
    if 'CMAKE_GENERATOR:INTERNAL=Visual Studio' not in cache:
        raise RuntimeError('This check requires a Visual Studio generator')
    check_modules(build_root / 'UrsaModules.tsv')
    generated_root = Path(re.search(r'^CMAKE_CACHEFILE_DIR:INTERNAL=(.+)$', cache, re.MULTILINE)[1])
    manifest = json.loads((build_root / 'UrsaProjectStructure.json').read_text(encoding='utf-8-sig'))
    projects = read_projects(build_root)
    registered, checked = set(), 0
    for target in manifest['targets']:
        name = target['name']
        if name not in projects:
            raise RuntimeError(f'Missing VS project: {name}')
        project = projects[name]
        if project['folder'] != target['folder']:
            raise RuntimeError(f'Wrong solution folder for {name}: {project["folder"]}')
        xml = ET.parse(project['path']).getroot()
        filters = ET.parse(str(project['path']) + '.filters').getroot()
        filter_map = {node.attrib['Include']: next((child.text or '' for child in node if child.tag.split('}')[-1] == 'Filter'), '')
                      for node in filters.iter() if 'Include' in node.attrib}
        for node in xml.iter():
            kind = node.tag.split('}')[-1]
            snapshot = name == 'UrsaCheckBindingsSnapshot' and kind == 'None' and node.get('Include', '').endswith('.hpp')
            if 'Include' not in node.attrib or (kind not in ('ClCompile', 'ClInclude') and not snapshot):
                continue
            include = node.attrib['Include']
            path = full_path(project['path'].parent / include)
            if inside(path, generated_root):
                if filter_map.get(include) != 'Generated':
                    raise RuntimeError(f'Wrong filter for generated file: {path}')
                continue
            if not inside(path, source_root) or inside(path, source_root / 'ThirdParty'):
                continue
            if not path.is_file():
                raise RuntimeError(f'Missing source on disk: {path}')
            relative = path.relative_to(source_root)
            expected = str(relative.parent) if relative.parent != Path('.') else ''
            actual = filter_map.get(include, '')
            if actual != expected:
                raise RuntimeError(f'Wrong filter for {relative} : {actual} (expected {expected})')
            if kind == 'ClCompile' and path in registered:
                raise RuntimeError(f'Source compiled in multiple targets: {relative}')
            registered.add(path)
            checked += 1
    editor = 'URSA_BUILD_EDITOR:BOOL=ON' in cache
    developer = 'URSA_BUILD_DEVELOPER:BOOL=ON' in cache
    player = 'URSA_BUILD_PLAYER:BOOL=ON' in cache
    tests = 'URSA_BUILD_TESTS:BOOL=ON' in cache
    check_products(projects, editor, developer, player)
    if not developer and not tests and {'Ursa.Editor', 'UrsaManagedEditorAssembly', 'UrsaManagedScriptCatalog'} & projects.keys():
        raise RuntimeError('Development assemblies leaked into the runtime workspace')
    directories = {'Source': True, 'Tools': True, 'Runtime': True, 'Engine': True, 'Developer': True, 'Editor': True, 'Tests': tests}
    for directory, enabled in directories.items():
        if not enabled:
            continue
        for file in (source_root / directory).rglob('*'):
            if file.suffix.lower() not in ('.cpp', '.hpp', '.h', '.inl') or not file.is_file():
                continue
            relative = file.relative_to(source_root).as_posix()
            if relative.startswith(('Tools/Python/', 'Tools/TracyMcp/Release/')):
                continue
            if not relative.startswith(('Source/Runtime/', 'Source/Developer/', 'Source/Editor/', 'Source/Programs/', 'Tests/')):
                raise RuntimeError(f'Production C++ outside Source: {relative}')
            if not developer and relative.startswith('Source/Developer/') and not relative.startswith(
                    ('Source/Developer/Packaging/', 'Source/Developer/ShaderTools/')):
                continue
            if not developer and re.match(r'^Source/Programs/(AssetImport|AssetMigrate|MeshMigrate|ScriptCompile)/', relative):
                continue
            if not player and relative.startswith('Source/Programs/ScriptPlayer/'):
                continue
            if not editor and relative.startswith(('Source/Developer/IdeBridge/', 'Source/Editor/', 'Source/Programs/IdeBridge/',
                                                   'Source/Programs/SceneAuthor/', 'Source/Programs/Editor/')):
                continue
            if relative.startswith('Tests/'):
                if not editor and (relative.startswith('Tests/Editor/') or relative == 'Tests/Headers/MaterialInspectorHeaderSmoke.cpp'):
                    continue
                if relative.startswith('Tests/Integration/'):
                    host_fixture = re.match(r'^Tests/Integration/(DotNetHostTests.cpp$|DotNetHost/)', relative)
                    editor_fixture = relative.split('/')[-1] in ('CaptureCliAcceptance.cpp', 'EditorSrpAcceptanceTests.cpp',
                                                               'ProfilerEditorWindowTests.cpp')
                    if not host_fixture and (not editor or (not player and not editor_fixture)):
                        continue
            if file not in registered:
                raise RuntimeError(f'Unregistered source: {relative}')
    if not tests and any(re.search(r'(Tests|Smoke|Benchmarks)$', name) or name == 'UrsaManagedTestAssemblies' for name in projects):
        raise RuntimeError('Test targets leaked into a production-only build')
    for name in ('EASTL', 'TracyClient', 'glfw', 'spdlog', 'assimp', 'zlibstatic', 'UrsaImGui'):
        if name in projects and not projects[name]['folder'].startswith('ThirdParty'):
            raise RuntimeError(f'Dependency is misclassified: {name}')
    managed_count = 0
    managed_manifest = build_root / 'Ide/Managed/Projects.json'
    if managed_manifest.is_file():
        for entry in json.loads(managed_manifest.read_text(encoding='utf-8-sig')):
            name = entry['name']
            if name not in projects:
                raise RuntimeError(f'Missing managed VS project: {name}')
            project = projects[name]
            if project['folder'] != entry['folder'] or project['path'] != full_path(entry['path']):
                raise RuntimeError(f'Wrong managed project mapping: {name}')
            xml = ET.parse(project['path']).getroot()
            for item in xml.findall('.//Compile[@Include]'):
                include = item.attrib['Include']
                if '$(' in include or '*' in include:
                    continue
                if not Path(include).is_absolute() or not Path(include).is_file():
                    raise RuntimeError(f'Managed source is not an existing original file: {include}')
                if inside(include, build_root):
                    raise RuntimeError(f'Managed IDE source points into build output: {include}')
            for item in xml.findall('.//ProjectReference[@Include]'):
                name = Path(item.attrib['Include']).stem
                if name not in projects:
                    raise RuntimeError(f'Unregistered managed reference: {name}')
            if project['node'] is not None and project['node'].find("Platform[@Project='Any CPU']") is None:
                raise RuntimeError(f'Missing managed platform mapping: {entry["name"]}')
            managed_count += 1
        description_path = build_root / 'UnifiedWorkspace.json'
        if editor and re.search(r'^URSA_PROJECT_DIR:PATH=.+$', cache, re.M) and description_path.is_file():
            description = json.loads(description_path.read_text(encoding='utf-8-sig'))
            if description['Ready']:
                for name in ('Ursa.Game', 'Ursa.EditorScripts'):
                    if name not in projects:
                        raise RuntimeError(f'Missing project script VS project: {name}')
                    path = projects[name]['path']
                    xml = ET.parse(path).getroot()
                    if xml.findall('.//Reference') or not xml.findall('.//ProjectReference'):
                        raise RuntimeError(f'Unified script project still uses binary framework references: {name}')
                    for item in xml.findall('.//Compile[@Include]'):
                        source = full_path(path.parent / item.attrib['Include'])
                        if not inside(source, Path(description['ProjectRoot']) / 'Assets') or not source.is_file():
                            raise RuntimeError(f'Script project does not link an original asset: {source}')
    print(f'Checked {len(manifest["targets"])} first-party targets, {checked} C++ file entries and '
          f'{managed_count} SDK C# projects; source paths, folders and references match.')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', required=True)
    check(parser.parse_args().build_dir)


if __name__ == '__main__':
    main_entry(main)
