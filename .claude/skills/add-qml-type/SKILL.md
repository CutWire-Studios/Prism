---
name: add-qml-type
description: Expose a new C++ type (item, model, controller or singleton) to QML correctly
argument-hint: <class name and what it does>
---
Expose this C++ type to QML: $ARGUMENTS. Read `.claude/rules/qml-types.md` first.

1. Choose the kind:
   - Visual item (`QQuickItem`/`QQuickPaintedItem`), such as `NodeGridItem`, `PreviewItem`: creatable
     `QML_ELEMENT`.
   - Feature controller QML binds to: a `QML_SINGLETON` (as `Compose`, `Takes`, `ExportQueue`,
     `HotkeyEditor` are) rather than more `AppController` methods.
   - List model: a `QAbstractListModel` subclass (`MediaBinModel`, `PedalboardModel`). Never JS arrays of
     objects.
2. Put logic and state in C++: `Q_PROPERTY` with `NOTIFY`, `Q_INVOKABLE` for actions. Keep heavy
   work off the GUI thread.
3. In the header add `QML_ELEMENT` (or `QML_NAMED_ELEMENT(Name)`; `QML_SINGLETON`;
   `QML_UNCREATABLE("reason")`) and `#include <QtQml/qqmlregistration.h>`.
4. A singleton that wraps an existing object declares `static T *create(QQmlEngine *, QJSEngine *)`
   returning it (`ExportQueue::create` sets `QJSEngine::CppOwnership`); its constructor must not have a
   default argument, or QML builds its own instance and never calls `create()`.
5. List the `.h` and `.cpp` under `SOURCES` of `qt_add_qml_module(prism_qml ...)` in
   `CMakeModules/PrismQml.cmake`, and add the header's directory to
   `target_include_directories(prism_qml PRIVATE ...)` (qmltyperegistrar includes by basename). Do not
   add the files to `SOURCES`/`HEADERS` in `CMakeLists.txt` as well. There is no `qmlRegister*` and no
   `qmldir` to edit.
6. Use it from QML with `import Prism`. "X is not a type" means step 5 is missing.
7. Add a unit test in the closest `tests/test_*.cpp`; a new test file is one `prism_add_test(test_x QML)`
   line in `tests/CMakeLists.txt`.
8. `/build`, `/test`, then `/run-app` to check the QML loads.
