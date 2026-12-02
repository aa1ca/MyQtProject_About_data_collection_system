#!/bin/bash
# ============================================================
# 麒麟侧一键构建脚本（在虚拟机里执行）
# 用法:  bash /mnt/hgfs/share/project/build_kylin.sh
# 源码:  /mnt/hgfs/share/project （Windows VSCode 改完保存即生效）
# 产物:  ~/kylin-build/build/project （虚拟机本地目录，编译快）
# ============================================================
set -e

# 1. 启用 GCC 11 工具集（系统默认 7.3 编不过 Qt6 头文件）
source /opt/rh/gcc-toolset-11/enable

# 2. Qt 6.5.3 环境
export QTDIR=/home/lhf/Qt/6.5.3/gcc_64
export PATH=$QTDIR/bin:$PATH
export LD_LIBRARY_PATH=$QTDIR/lib:${LD_LIBRARY_PATH:-}

# 3. 独立构建目录（不污染共享目录、不与 Windows 编译产物混）
SRC=/mnt/hgfs/share/project
BUILD_DIR=$HOME/kylin-build
mkdir -p "$BUILD_DIR"
cd "$BUILD_DIR"

# 4. qmake + make（源码变化后增量编译，很快）
echo "== qmake =="
qmake "$SRC/project.pro" -spec linux-g++ CONFIG+=debug
echo "== make（增量）=="
make -j"$(nproc)"

echo ""
echo "=============================================="
echo "构建完成，运行: ~/kylin-build/build/project"
echo "=============================================="
