# 微信小程序独立拆分指南

> 将 miniprogram 从 ESP32 混合项目中独立成单独的 Git 仓库

## 📋 目录

- [方案对比](#方案对比)
- [推荐方案：完全独立仓库](#推荐方案完全独立仓库)
- [详细实施步骤](#详细实施步骤)
- [配置文件处理](#配置文件处理)
- [依赖关系管理](#依赖关系管理)
- [版本发布策略](#版本发布策略)
- [常见问题](#常见问题)

---

## 方案对比

### 方案A：完全独立仓库 ⭐⭐⭐⭐⭐（强烈推荐）

```
esp32-blink/                    ← ESP32 固件仓库
├── main/
├── components/
└── CMakeLists.txt

env-monitor-wechat/             ← 小程序独立仓库
├── app.js
├── pages/
├── config/
└── cloudfunctions/
```

**优点**：
- ✅ 完全独立，互不影响
- ✅ 独立版本管理和发布流程
- ✅ 清晰的权限控制
- ✅ 代码库更小，更快

**缺点**：
- 需要维护两个仓库
- 部分共享配置需要同步

**适合**：长期维护、团队协作、正式项目

---

### 方案B：Git Submodule ⭐⭐⭐☆☆

**优点**：
- 代码物理独立
- 可独立版本控制
- 主仓库保持完整历史

**缺点**：
- Submodule 操作复杂
- 新手容易搞混
- 克隆时需要 `--recursive`

**适合**：需要保留完整历史、高级用户

---

### 方案C：Monorepo（Lerna/Turbo）⭐⭐⭐⭐

```
esp32-env-monitor/
├── packages/
│   ├── firmware/          ← ESP32 固件
│   └── miniprogram/       ← 小程序
├── lerna.json
└── package.json
```

**优点**：
- 统一管理，包之间独立
- 共享工具和配置
- 跨包依赖管理方便

**缺点**：
- 需要学习 Monorepo 工具
- 配置相对复杂
- 小型项目可能过度工程化

**适合**：多个相关项目、需要共享代码、专业团队

---

## 推荐方案：完全独立仓库

基于你的项目特点，**强烈推荐使用方案A**：

1. **技术栈差异大**：C/C++ (ESP-IDF) vs JavaScript (微信小程序)
2. **发布周期不同**：固件烧录 vs 小程序审核
3. **维护团队可能不同**：嵌入式开发 vs 前端开发
4. **项目规模适中**：不需要 Monorepo 的复杂性

---

## 详细实施步骤

### 步骤1：准备工作

#### 1.1 创建新的 GitHub 仓库

```bash
# 在 GitHub 上创建新仓库
# - Repository name: env-monitor-wechat (或你喜欢的名字)
# - Description: WeChat Mini Program for ESP32 Environment Monitor
# - Visibility: Public 或 Private (根据需求)
# - ❌ 不要初始化 README、.gitignore、LICENSE (我们会从现有代码复制)
```

#### 1.2 备份当前状态

```bash
# 在当前项目目录下
cd /Users/jefferysun/esp32/blink

# 确保所有更改已提交
git status
git add -A
git commit -m "chore: 准备拆分小程序到独立仓库"

# 创建备份分支（以防万一）
git branch backup-before-split
```

---

### 步骤2：提取小程序代码

#### 2.1 复制文件到新位置

```bash
# 创建新目录（在项目根目录外）
cd /Users/jefferysun/esp32
mkdir env-monitor-wechat && cd env-monitor-wechat

# 初始化新仓库
git init

# 从旧项目复制小程序代码（排除不需要的文件）
rsync -av --progress \
  --exclude='.git/' \
  --exclude='miniprogram_npm/' \
  --exclude='node_modules/' \
  --exclude='*.log' \
  --exclude='config.local.js' \
  --exclude='app.js.placeholder' \
  ../blink/miniprogram/ .

# 或者手动复制关键文件
cp -r ../blink/miniprogram/app.js .
cp -r ../blink/miniprogram/app.json .
cp -r ../blink/miniprogram/app.wxss .
cp -r ../blink/miniprogram/project.config.json .
cp -r ../blink/miniprogram/project.private.config.json .
cp -r ../blink/miniprogram/sitemap.json .
cp -r ../blink/miniprogram/package.json .
cp -r ../blink/miniprogram/.gitignore .
cp -r ../blink/miniprogram/config/ ./config/
cp -r ../blink/miniprogram/pages/ ./pages/
cp -r ../blink/miniprogram/cloudfunctions/ ./cloudfunctions/
cp -r ../blink/miniprogram/scripts/ ./scripts/
cp -r ../blink/miniprogram/config.local.example.js .
```

---

### 步骤3：配置新仓库

#### 3.1 创建独立的 .gitignore

```bash
cat > .gitignore << 'EOF'
# ===========================================
# 🔐 微信小程序 - .gitignore
# ===========================================

# -------------------------------------------
# 🚨 敏感信息 & 凭证
# -------------------------------------------

# 本地配置（包含真实Token）
config.local.js
*config.local.*

# 云函数本地配置
cloudfunctions/*/config.json
!cloudfunctions/*/config.example.json

# -------------------------------------------
# 📦 依赖 & 编译产物
# -------------------------------------------

# Node.js 依赖
node_modules/

# 小程序编译产物
miniprogram_npm/

# 构建输出
dist/
build/

# -------------------------------------------
# 📱 开发工具生成
# -------------------------------------------

# 微信开发者工具
.miniprogram/
.project.config.json.backup

# IDE 配置
.vscode/
.idea/
*.swp
*.swo
*~

# -------------------------------------------
# 📝 日志 & 临时文件
# -------------------------------------------
*.log
debug/
tmp/
temp/
.DS_Store

# -------------------------------------------
# 📊 其他
# -------------------------------------------
app.js.placeholder
*.backup
*.old
EOF
```

#### 3.2 更新 package.json

```bash
cat > package.json << 'EOF'
{
  "name": "env-monitor-wechat",
  "version": "1.6.1",
  "description": "WeChat Mini Program for ESP32 Environment Monitor - Real-time air quality monitoring with multiple sensors",
  "main": "app.js",
  "scripts": {
    "test": "echo \"Error: no test specified\" && exit 1",
    "pre-publish": "./scripts/pre-publish-check.sh"
  },
  "keywords": [
    "wechat",
    "miniprogram",
    "esp32",
    "environment-monitor",
    "air-quality",
    "influxdb",
    "iot"
  ],
  "author": "Your Name <your.email@example.com>",
  "license": "MIT",
  "repository": {
    "type": "git",
    "url": "https://github.com/YOUR_USERNAME/env-monitor-wechat.git"
  },
  "bugs": {
    "url": "https://github.com/YOUR_USERNAME/env-monitor-wechat/issues"
  },
  "homepage": "https://github.com/YOUR_USERNAME/env-monitor-wechat#readme"
}
EOF
```

#### 3.3 创建 README.md

```bash
cat > README.md << 'EOF'
# Environment Monitor - WeChat Mini Program 📱

[![Version](https://img.shields.io/badge/version-1.6.1-blue.svg)](./CHANGELOG.md)
[![License](https://img.shields.io/badge/license-MIT-green.svg)](./LICENSE)
[![Platform](https://img.shields.io/badge/platform-WeChat%20Mini%20Program-brightgreen.svg)](https://developers.weixin.qq.com/miniprogram/dev/framework/)

> 基于 ESP32 硬件的实时环境监测微信小程序，支持多传感器数据展示与历史曲线分析。

## ✨ 功能特性

- 📊 **实时数据监测**：温度、湿度、PM2.5、TVOC、CO2 等多传感器数据
- 📈 **历史曲线分析**：支持时间范围选择的数据可视化
- 🔄 **自动刷新**：智能数据更新机制
- ☁️ **云函数代理**：支持通过微信云函数安全访问 InfluxDB
- 📱 **响应式设计**：适配不同屏幕尺寸
- 🔒 **安全降级**：云函数超时自动切换直连模式

## 🏗️ 技术架构

```
┌─────────────────┐     ┌─────────────────┐     ┌─────────────────┐
│   ESP32 设备     │────▶│  InfluxDB Cloud │◀────│  微信小程序      │
│  (数据采集)      │     │   (数据存储)     │     │  (数据展示)      │
└─────────────────┘     └─────────────────┘     └─────────────────┘
                               ▲                         │
                               │                         │
                        ┌──────┴──────┐           ┌──────┴──────┐
                        │ 微信云函数   │           │  直接连接    │
                        │ (安全代理)  │           │  (备用方案)  │
                        └─────────────┘           └─────────────┘
```

## 📦 快速开始

### 前置要求

- [微信开发者工具](https://developers.weixin.qq.com/miniprogram/dev/devtools/download.html) (最新版)
- InfluxDB Cloud 账号（或自建 InfluxDB 实例）
- ESP32 硬件设备（运行环境监测固件）

### 安装步骤

1. **克隆仓库**
   ```bash
   git clone https://github.com/YOUR_USERNAME/env-monitor-wechat.git
   cd env-monitor-wechat
   ```

2. **安装依赖**
   ```bash
   # 安装 npm 依赖（如果有）
   npm install
   
   # 或使用微信开发者工具自动安装
   ```

3. **配置环境**
   
   复制示例配置文件并填写真实信息：
   ```bash
   cp config.local.example.js config.local.js
   ```
   
   编辑 `config.local.js`：
   ```javascript
   module.exports = {
     INFLUXDB_URL: 'your-influxdb-url',
     INFLUXDB_TOKEN: 'your-token',
     INFLUXDB_ORG: 'your-org',
     // ...其他配置
   };
   ```

4. **导入微信开发者工具**
   - 打开微信开发者工具
   - 选择"导入项目"
   - 选择本目录（`env-monitor-wechat`）
   - 填写 AppID（或使用测试 AppID）
   - 点击"确定"导入

5. **编译运行**
   - 点击"编译"按钮
   - 在模拟器中预览
   - 或扫描二维码在真机测试

## 🔧 配置说明

### 主要配置文件

| 文件 | 说明 | 是否提交到Git |
|------|------|---------------|
| `config/local.example.js` | 配置模板 | ✅ 是 |
| `config/local.js` | 本地配置（含敏感信息） | ❌ 否 |
| `config/sensors.js` | 传感器定义 | ✅ 是 |
| `project.config.json` | 项目配置 | ✅ 是 |
| `app.js` | 主逻辑（含默认值） | ✅ 是 |

### 环境变量

| 变量名 | 说明 | 必需 | 示例 |
|--------|------|------|------|
| `INFLUXDB_URL` | InfluxDB 服务器地址 | ✅ | `https://us-east-1-1.aws.cloud2.influxdata.com` |
| `INFLUXDB_TOKEN` | 访问令牌 | ✅ | `your-token-here` |
| `INFLUXDB_ORG` | 组织名称 | ✅ | `your-org-name` |
| `INFLUXDB_BUCKET` | 数据桶名称 | ✅ | `sensor_data` |

## 📚 文档

- [📘 发布指南](./docs/PUBLISH_GUIDE.md) - 版本发布流程
- [🔧 配置文档](./CONFIG.md) - 详细配置说明
- [🐛 问题排查](./TROUBLESHOOTING.md) - 常见问题解决
- [📝 更新日志](./CHANGELOG.md) - 版本历史

## 🤝 贡献指南

欢迎提交 Issue 和 Pull Request！

1. Fork 本仓库
2. 创建特性分支 (`git checkout -b feature/amazing-feature`)
3. 提交更改 (`git commit -m 'Add amazing feature'`)
4. 推送到分支 (`git push origin feature/amazing-feature`)
5. 提交 Pull Request

### 代码规范

- 遵循现有的代码风格
- 运行 `npm run pre-publish` 检查代码质量
- 更新相关文档
- 添加必要的注释

## 📄 许可证

本项目采用 [MIT License](./LICENSE) 开源。

## 🙏 致谢

- [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) - ESP32 开发框架
- [InfluxDB](https://www.influxdata.com/) - 时序数据库
- [微信小程序](https://developers.weixin.qq.com/miniprogram/dev/framework/) - 运行平台

## 📞 联系方式

- **Issues**: [GitHub Issues](https://github.com/YOUR_USERNAME/env-monitor-wechat/issues)
- **Email**: your.email@example.com

## 🗺️ 路线图

查看 [PROJECT_ROADMAP.md](./PROJECT_ROADMAP.md) 了解未来计划。

---

**⭐ 如果这个项目对你有帮助，请给一个 Star 支持一下！**

EOF
```

---

### 步骤4：初始化 Git 并推送

#### 4.1 初始提交

```bash
# 添加所有文件
git add .

# 检查状态（确保没有敏感文件）
git status

# 创建初始提交
git commit -m "feat: 初始化微信小程序独立仓库 (v1.6.1)

从 esp32-blink 项目拆分:
- 完整的小程序源代码
- 云函数代理实现
- 传感器配置和管理
- 发布工具和文档

主要功能:
- 多传感器实时数据展示
- InfluxDB 数据查询（支持云函数+直连双模式）
- 智能降级机制
- 自动发现传感器

版本: v1.6.1 (基于 blink 项目的最新版本)"
```

#### 4.2 关联远程仓库并推送

```bash
# 添加远程仓库（替换为你的仓库地址）
git remote add origin https://github.com/YOUR_USERNAME/env-monitor-wechat.git

# 重命名主分支为 main
git branch -M main

# 推送到 GitHub
git push -u origin main

# 创建 v1.6.1 标签
git tag -a v1.6.1 -m "v1.6.1 - 初始独立版本"
git push origin v1.6.1
```

---

### 步骤5：清理原仓库

#### 5.1 从原仓库移除小程序代码

```bash
# 回到原项目
cd /Users/jefferysun/esp32/blink

# 移除 miniprogram 目录（但保留 Git 历史）
git rm -r --cached miniprogram/
git commit -m "refactor: 移除小程序代码至独立仓库

小程序已迁移到: https://github.com/YOUR_USERNAME/env-monitor-wechat

请使用新仓库进行小程序开发和维护。"

# 推送更新
git push origin main
```

#### 5.2（可选）添加 Submodule 引用

如果你希望在原仓库保留对小程序的引用：

```bash
# 添加为子模块
git submodule add https://github.com/YOUR_USERNAME/env-monitor-wechat.git miniprogram

# 提交变更
git add .gitmodules miniprogram
git commit -m "feat: 添加小程序为 Git 子模块"

# 推送
git push origin main
```

**注意**：这样其他人克隆时需要：
```bash
git clone --recurse-submodules https://github.com/YOUR_USERNAME/esp32-blink.git
```

---

## 配置文件处理

### 敏感信息管理

#### 必须保留在本地（不提交）的文件：

```
❌ 不提交：
- config.local.js        (包含 InfluxDB Token)
- credentials.*          (包含各种密钥)
- cloudfunctions/*/config.json  (云函数配置)

✅ 提交模板：
- config.local.example.js (示例配置)
- cloudfunctions/*/config.example.json
```

#### 共享配置同步策略：

**选项1：手动同步（简单）**
```
当 InfluxDB 配置变化时：
1. 更新 env-monitor-wechat/config.local.example.js
2. 更新 esp32-blink/QUICKSTART_CREDENTIALS.md
3. 分别提交到两个仓库
```

**选项2：脚本自动化（进阶）**
```bash
# 创建 sync-config.sh
#!/bin/bash
# 同步共享配置到两个仓库

CONFIG_FILE="config.local.example.js"

# 复制到两个位置
cp "$CONFIG_FILE" /path/to/env-monitor-wechat/
cp "$CONFIG_FILE" /path/to/esp32-blink/

echo "✅ 配置已同步"
```

---

## 依赖关系管理

### 小程序独立后的依赖关系图

```
env-monitor-wechat (独立仓库)
├── 微信小程序框架 (平台提供)
├── npm 包:
│   └── (目前无外部依赖)
├── 云函数:
│   └── queryInfluxDB (内嵌)
└── 外部服务:
    ├── InfluxDB Cloud (数据存储) ⚠️ 共享
    └── 微信云开发 (可选) ⚠️ 平台服务

esp32-blink (原始仓库)
├── ESP-IDF 框架
├── 组件库:
│   ├── influxdb_writer
│   ├── mqtt_cloud
│   └── wifi_web
└── 外部服务:
    ├── InfluxDB Cloud (数据写入) ⚠️ 共享
    ├── MQTT Broker (可选)
    └── WiFi 网络
```

### 共享资源处理

#### InfluxDB 配置

**问题**：ESP32 和小程序都连接同一个 InfluxDB

**解决方案**：

1. **创建专用 Token**（推荐）：
   - ESP32：Write-only Token（只写权限）
   - 小程序：Read-only Token（只读权限）
   - 提高安全性

2. **配置文档同步**：
   - 在两个仓库维护各自的 `config.example.js`
   - 保持文档更新一致

---

## 版本发布策略

### 独立版本号

建议小程序使用独立的语义化版本：

```
格式：MAJOR.MINOR.PATCH

示例：
- v1.0.0 - 初始独立版本
- v1.0.1 - Bug 修复
- v1.1.0 - 新增功能（如导出功能）
- v2.0.0 - 重大重构或不兼容变更
```

### 与 ESP32 固件的版本对应关系

| 小程序版本 | 固件版本 | 兼容性说明 |
|-----------|---------|-----------|
| v1.6.1 | v1.6.x | 完全兼容 |
| v1.7.0 | v1.6.x | 向后兼容（新功能可选） |
| v2.0.0 | v2.0.0 | 需要配合新固件 |

**建议**：在 README 中注明兼容的固件版本

### 发布检查清单

每次发布前运行：

```bash
# 1. 运行自动化检查
./scripts/pre-publish-check.sh

# 2. 手动验证
- [ ] 更新 version 号（package.json, app.json）
- [ ] 更新 CHANGELOG.md
- [ ] 测试所有主要功能
- [ ] 检查敏感信息未泄露
- [ ] 更新文档（如有 API 变更）

# 3. 创建 Release
git tag -a v1.x.x -m "版本说明"
git push origin v1.x.x
# 在 GitHub 创建 Release
```

---

## 常见问题

### Q1: 拆分后如何保持两个仓库同步？

**A: 几种策略**：

1. **松耦合**（推荐）：通过文档和约定保持同步
2. **Submodule**：使用 Git Submodule 关联
3. **CI/CD 自动化**：GitHub Actions 同步配置

### Q2: 历史记录会丢失吗？

**A: 不会**：

- 使用 `git rm --cached` 只是从当前分支移除
- Git 历史中仍可查看
- 新仓库从当前状态开始，无历史包袱

如果需要保留完整历史，可以使用 `git filter-repo` 或 `git filter-branch`（高级操作）

### Q3: 如何处理共享的文档？

**A: 两种方案**：

1. **复制一份**到新仓库（简单但有冗余）
2. **创建第三个文档仓库**（docs 仓库），两个项目都引用

### Q4: 云函数怎么办？

**A: 云函数跟随小程序仓库**：

- 云函数是小程序的一部分
- 部署在微信云开发环境中
- 与 ESP32 代码无关

### Q5: 拆分后如何协作？

**A: 独立邀请协作者**：

```bash
# 小程序仓库
- 邀请前端开发者
- 设置 Write 权限

# ESP32 仓库  
- 邀请嵌入式开发者
- 单独设置权限
```

---

## 🎯 下一步行动清单

### 立即执行（今天）

- [ ] 在 GitHub 创建新仓库 `env-monitor-wechat`
- [ ] 执行步骤2-4完成代码提取和初始化
- [ ] 测试新仓库的小程序能否正常编译运行

### 本周内完成

- [ ] 更新原仓库的 README，指向新仓库
- [ ] 通知团队成员（如有）关于仓库拆分
- [ ] 设置新仓库的 GitHub Actions（可选）
- [ ] 配置 Webhook 或自动化（可选）

### 长期优化

- [ ] 创建只读/只写 Token 分离权限
- [ ] 建立配置同步机制
- [ ] 完善两个仓库的文档
- [ ] 考虑添加 CI/CD 流水线

---

## 📞 需要帮助？

如果在拆分过程中遇到问题：

1. 查看本文档的常见问题部分
2. 检查 Git 命令是否正确执行
3. 参考 [Git 官方文档](https://git-scm.com/doc)
4. 提交 Issue 到任一仓库

---

**祝拆分顺利！🎉**

📅 最后更新: 2026-09-15
👤 维护者: Your Name