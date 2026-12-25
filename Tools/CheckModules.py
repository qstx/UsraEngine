"""Validate the production targets exported by CMake, including header visibility."""
from collections import defaultdict
from functools import cache
from pathlib import Path
import re
import sys


LAYERS = ('Runtime', 'Engine', 'Host', 'Developer', 'Editor', 'Program')
INCLUDE = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.MULTILINE)


def check(manifest):
    graph = defaultdict(lambda: defaultdict(list))
    for line in manifest.read_text(encoding='utf-8').splitlines():
        key, name, value = line.split('\t')
        graph[name][key].append(value)

    layers = {}
    for name, properties in graph.items():
        if len(properties['module']) != 1 or properties['module'][0] not in LAYERS:
            raise ValueError(f'Missing, duplicate or invalid declaration: {name}')
        layers[name] = LAYERS.index(properties['module'][0])

    def links(name):
        return set(graph[name]['LINK_LIBRARIES'] + graph[name]['INTERFACE_LINK_LIBRARIES'])

    visited = set()

    def visit(name, path):
        if name in path:
            raise ValueError('Dependency cycle: ' + ' -> '.join((*path, name)))
        if name in visited:
            return
        for dep in links(name).union(graph[name]['MANUALLY_ADDED_DEPENDENCIES']):
            if dep not in layers:
                raise ValueError(f'Missing dependency: {name} -> {dep}')
            visit(dep, (*path, name))
            if layers[name] < layers[dep]:
                raise ValueError(f'Reverse dependency: {name} -> {dep}')
        visited.add(name)

    for name in graph:
        visit(name, ())

    @cache
    def exported(name):
        return {name}.union(*(exported(dep) for dep in graph[name]['INTERFACE_LINK_LIBRARIES']))

    owners = {}
    roots = set()
    for name, properties in graph.items():
        for key in ('INCLUDE_DIRECTORIES', 'INTERFACE_INCLUDE_DIRECTORIES'):
            roots.update(Path(p) for p in properties[key] if '$<' not in p)
        for source in properties['SOURCES']:
            path = Path(source)
            if path in owners:
                raise ValueError(f'Duplicate source: {path} ({owners[path]}, {name})')
            owners[path] = name

    # Some libraries share an include root (Engine and DotNetHost). Resolve
    # the actual provider of each header even when MSVC can already see it.
    headers = defaultdict(set)
    private = set()
    for path, name in owners.items():
        if not any(path.is_relative_to(root) for root in graph[name]['INTERFACE_INCLUDE_DIRECTORIES']):
            private.add(path)
        for root in roots:
            if path.is_relative_to(root):
                headers[path.relative_to(root)].add(path)

    for path, name in owners.items():
        if path.as_posix() in graph[name]['URSA_GENERATED']:
            continue
        if not path.is_file():
            raise ValueError(f'Missing source: {path}')
        public = path.suffix in ('.h', '.hpp', '.inl') and path not in private
        visible = exported(name) if public else {name}.union(*(exported(dep) for dep in links(name)))
        for include in INCLUDE.findall(path.read_text(encoding='utf-8-sig')):
            providers = headers.get(Path(include), set())
            if '..' in Path(include).parts or Path(include).is_absolute():
                provider = (path.parent / include).resolve()
                if provider in owners:
                    providers = {provider}
            if providers and not any(owners[p] in visible and (p not in private or (not public and owners[p] == name))
                                     for p in providers):
                raise ValueError(f'Undeclared header: {path} includes {include} from {sorted(providers)}')

    print(f'Validated {len(graph)} production modules and bridges, {len(owners)} sources')


if __name__ == '__main__':
    try:
        check(Path(sys.argv[1]))
    except ValueError as error:
        sys.exit(str(error))
