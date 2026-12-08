#!/usr/bin/env bash
# 构建环境补丁：为 Ubuntu 18.04 的 Qt 5.9.5 头文件回移 Qt 5.10 引入的
# QMetaObject::invokeMethod(context, functor, type) 重载。
# 只改 .local-deps/compat227 解包头文件，不触碰仓库 src/** 与系统目录。
set -euo pipefail

XC_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
QOBJECTDEFS="${XC_ROOT}/.local-deps/compat227/root/usr/include/x86_64-linux-gnu/qt5/QtCore/qobjectdefs.h"
IMPL_HEADER="${QOBJECTDEFS%/*}/compat227_invoke_impl.h"

[[ -f "${QOBJECTDEFS}" ]] || {
    printf '[compat227] 缺少 %s，请先执行 compat227-bootstrap.sh\n' "${QOBJECTDEFS}" >&2
    exit 1
}

if grep -q 'compat227_detail' "${QOBJECTDEFS}"; then
    printf '[compat227] Qt 头文件补丁已应用，跳过\n'
    exit 0
fi

cat > "${IMPL_HEADER}" <<'EOF'
// compat227: Qt 5.10+ QMetaObject::invokeMethod(context, functor, type) 回移实现。
// 仅存在于构建环境的解包 Qt 头文件，不修改任何业务源码，也不改变 Qt 运行库。
#ifndef COMPAT227_INVOKE_IMPL_H
#define COMPAT227_INVOKE_IMPL_H

#include <QtCore/qtimer.h>

namespace compat227_detail {

template <typename Func1>
inline bool invoke_method_functor(QObject *object, Func1 functor, Qt::ConnectionType type)
{
    if (!object) {
        return false;
    }
    if (type == Qt::DirectConnection) {
        functor();
        return true;
    }
    QTimer::singleShot(0, object, functor);
    return true;
}

}  // namespace compat227_detail

#endif  // COMPAT227_INVOKE_IMPL_H
EOF

python3 - "${QOBJECTDEFS}" <<'PY'
import sys
path = sys.argv[1]
with open(path, encoding='utf-8') as handle:
    text = handle.read()
assert 'struct Q_CORE_EXPORT QMetaObject\n' in text
assert '    QObject *newInstance(QGenericArgument' in text
assert 'QT_END_NAMESPACE\n' in text
assert 'compat227_detail' not in text
text = text.replace(
    'struct Q_CORE_EXPORT QMetaObject\n',
    '// compat227: Qt 5.10+ functor invokeMethod 回移（构建环境头文件补丁）\n'
    'namespace compat227_detail {\n'
    'template <typename Func1>\n'
    'bool invoke_method_functor(QObject *object, Func1 functor, Qt::ConnectionType type);\n'
    '}\n\n'
    'struct Q_CORE_EXPORT QMetaObject\n', 1)
text = text.replace(
    '    QObject *newInstance(QGenericArgument',
    '    // compat227: Qt 5.10+ functor overload，覆盖 4 处 QueuedConnection 调用。\n'
    '    template <typename Func1>\n'
    '    static inline bool invokeMethod(QObject *object, Func1 functor,\n'
    '                                    Qt::ConnectionType type = Qt::AutoConnection)\n'
    '    {\n'
    '        return compat227_detail::invoke_method_functor(object, functor, type);\n'
    '    }\n\n'
    '    QObject *newInstance(QGenericArgument', 1)
with open(path, 'w', encoding='utf-8') as handle:
    handle.write(text)
PY

printf '[compat227] Qt 5.9.5 头文件补丁完成（invokeMethod functor overload）\n'
