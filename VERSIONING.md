# Git 版本管理约定

- 一个统一 Git，各固件/工具按自己的目录和工作区独立维护；任务入口见 [PROJECTS.md](PROJECTS.md)。不要把仓库根目录当作每次修改的默认上下文，也不要创建重复源码副本或嵌套 Git 仓库。
- 整理前最新固件保存点为 `e6d1866`；中文目录整理前源码与硬件原件另存于 `archive/workspace-before-20261214` 及 `hardware`，旧本地发行包保留在导航目录的历史归档。

- `main`：已完成本地验证、可交付的共同基线。
- 新开发使用 `feature/<简短名称>`，修复使用 `fix/<简短名称>`；合并前运行对应测试并更新验证记录。
- 发布使用语义版本标签 `v主版本.次版本.修订号`；初始基线 `v0.4.1`，当前版本 `v0.4.2`。已发布标签不改写，修复另建版本。
- 本次 `v0.4.1` 是整个仓库的版本标签；新板当前已验证应用内版本仍为 `0.4.0`，旧板为 `0.3.0`。保留原已验证固件标识与哈希，未为建立仓库重新生成固件。
- 固件按代际与模组各自独立放置：`firmware/new/R8`、`firmware/new/R2`、`firmware/old/R8`、`firmware/old/R2`。工程内固定模组，避免通过同一工程切换并误烧不同 PSRAM 配置。
- 硬件引脚、PSRAM 模式或默认屏幕变更应在提交说明和 CHANGELOG 中明确说明。
- 构建 BIN/EXE 保留本地或作为后续发布附件，不提交到源码历史。`dependencies.lock` 和 `sdkconfig.defaults*` 必须提交；自动生成的 `sdkconfig` 不提交。

常用操作：

```powershell
git status
git switch -c fix/example
# 修改并测试
git add <本次修改的文件>
git commit -m "fix: describe the behavior change"
git push -u origin fix/example
```

发布由维护者完成：更新 CHANGELOG 和应用版本，提交后创建带说明的标签，再推送分支与标签。需要恢复旧版时先查看该标签创建新分支，不覆盖当前未提交工作：

```powershell
git switch -c inspect-v0.4.1 v0.4.1
```

本仓库中的电脑工具与旧工作目录中的已部署 EXE 是不同用途：后续源码修改以本仓库为准，验证后重新打包并替换部署文件，避免两份源码各自继续修改。
