---
paths:
  - "include/app/**"
  - "src/main.cpp"
  - "CMakeModules/PrismQml.cmake"
---

# Registering C++ types with QML

C++ types are registered by the `Prism` QML module (`qt_add_qml_module(prism_qml URI Prism STATIC ...)`
in `CMakeModules/PrismQml.cmake`) via `QML_ELEMENT` macros. There is no `qmlRegister*` call and no
`setContextProperty`; `src/main.cpp` only loads `qrc:/qt/qml/Prism/src/qml/Main.qml`.

- Put `QML_ELEMENT` (or `QML_NAMED_ELEMENT(Name)`; `QML_SINGLETON` for singletons;
  `QML_UNCREATABLE("reason")` for types QML must not create) in the class, include
  `<QtQml/qqmlregistration.h>`, and list its `.h` and `.cpp` under `SOURCES` of `qt_add_qml_module`
  in `PrismQml.cmake`. A class in `prism_core` (`CMakeLists.txt` `SOURCES`/`HEADERS`) that is not in
  that list is not registered.
- Add the header's directory to `target_include_directories(prism_qml PRIVATE ...)`: qmltyperegistrar
  includes headers by bare basename.
- Singletons that wrap an existing object (`AppController`, `ThemeManager`, `ExportQueue`) declare
  `static T *create(QQmlEngine *, QJSEngine *)` returning it. Do not give such a class a default
  argument on its constructor: a default-constructible singleton makes QML build its own instance and
  skip `create()` (see the comment on `AppController`'s constructor).
- Singletons QML creates itself (`HotkeyEditor`) reach app state through `AppController::instance()`.
- `QML_NAMED_ELEMENT` types are used by that name, not the class name: `Updates`, `Workspaces`,
  `LayoutMemory`, `Compose`, `Takes`, `ExportQueue`, `Compositor`.
- Enums QML needs are mirrored by hand in `src/qml/components/nodes/NodePalette.qml` (`nodeType`,
  `portKind`, `edgeKind`) and must match `ClipGraph.h` declaration order. `Kind` numbers (for example
  `kind === 15` in `NodeDelegate.qml`) are literals too.
- "X is not a type" at runtime means the header is missing from `PrismQml.cmake` or the module was not
  rebuilt.
