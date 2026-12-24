# Version policy

- Target only the current version. Change APIs, bindings, file formats and protocols directly. Do not add legacy aliases, fallback readers or migration paths for older versions.
- Update current consumers, generated bindings, tests, examples and documentation together. Preserve references in current project assets and document any rebuild or reimport requirements.

# Code style

- Follow `.clang-format`, `.editorconfig`, and `CODING_STYLE.md` for first-party C++.
- Use clang-format 19. Run `Tools/Format.py --check` or build the `UrsaEngineFormatCheck` target after changing C++.
- Keep a blank line between method definitions. Keep opening braces on their own lines and braces around control-flow bodies.
- Use PascalCase for namespaces, types, enumeration values, and methods and camelCase for fields, parameters, and local variables, as specified in `CODING_STYLE.md`. Keep resource IDs stable when renaming C++ symbols.
- Do not format `ThirdParty`, generated assets, or build output.
