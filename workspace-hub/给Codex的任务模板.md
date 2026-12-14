# 每次只给一个工程和一个问题

```text
工程：D:/esp32-camera/firmware/new/R8
问题：相册切换出现……
期望：切换后照片和信息同步出现。
范围：先检查相册加载与显示提交，不改采集参数、引脚和其他板卡。
验证：运行相册呈现/删除相关测试，并构建当前 R8。
```

常用替换：

- 预览/撕裂：display.c、jpeg_fixed_preview.c、camera_preview_task。
- 四键检测：key_test_main.c、key_test_model.c、key_test_render.c。
- 按键行为/菜单：ui_model.c、ui_render.c。
- TF 卡：sd_card.c、photo_store.c。
- 板上网页：web_service.c、main/web。
- 电脑工具：直接打开对应工具目录，不需要带入固件。

不必每次贴原理图、完整日志或所有验证文档；出现明确需要时再补相关片段。
