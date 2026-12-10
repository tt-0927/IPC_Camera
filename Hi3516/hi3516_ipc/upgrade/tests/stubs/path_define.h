/**
 * @FilePath     : path_define.h
 * @Author       : zhouzr@kfb.cn
 * @Date         : 2026-11-20 11:39:13
 * @LastEditors  : zhouzr@kfb.cn
 * @LastEditTime : 2026-11-20 14:42:00
 * @Description  : 主机测试路径桩：指向不存在的上传目录，误调清理时立即失败
 */
#pragma once
/* 指向必然不存在的目录：主机测试不调用上传清理，若生产代码误触，删除操作
 * 应因目录缺失直接失败，而不是误删开发机上的真实文件。 */
#define UPLOAD_PATH "/nonexistent-upgrade-host-test-upload"
