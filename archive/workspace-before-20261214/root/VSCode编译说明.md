# VS Code 编译入口

本机 ESP-IDF 5.4.4 插件在中文工程路径下运行 Kconfig 出错，导致没有生成 build.ninja。已将两套实际工程迁移到英文路径，旧目录以 Junction 指向实际工程，源码只有一份。

- R8：`D:\esp32-camera\firmware-n16r8_dram`，PSRAM 关闭。
- R2：`D:\esp32-camera\firmware-n16r2_psram`，2 MB Quad PSRAM。

双击当前目录的 `打开R8工程.code-workspace` / `打开R2工程.code-workspace`，或者 `open-r8-vscode.cmd` / `open-r2-vscode.cmd`。命令文件会使用本机已经安装 ESP-IDF 插件的 esp-idf 配置文件。

打开后确认状态栏“ESP-IDF 当前项目”为 `D:\esp32-camera\...`，然后点击“构建项目”，等待完成。也可使用 Ctrl+Shift+B 的 Camera: Build。构建不需要串口；“烧录”才需要连接设备并选择正确的串口和方式。

不要在插件内打开 `D:\esp32相机\firmware-...` 的中文路径入口，也不要打开归档工程。CMake 缓存包含绝对路径，不能把其他目录的 build 复制来继续构建；原缓存已归档，新的 build 在英文工程中生成。

无需重新安装 ESP-IDF，也无需重新创建项目。后续编辑和构建都使用上面纯英文的实际目录；原目录入口仅用于兼容已有文档和本地模拟器。

验证结果：两套英文路径工程完整编译通过；R2 已实际点击 VS Code ESP-IDF 的“构建项目”并显示 Build Successful。迁移后本地 13 项功能测试通过。
