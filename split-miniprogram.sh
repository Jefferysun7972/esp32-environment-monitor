#!/bin/bash
# 微信小程序独立拆分脚本
set -e

echo "🚀 开始拆分微信小程序..."

# 配置
GITHUB_USER="Jefferysun7972"
REPO_NAME="env-monitor-wechat"
SOURCE="/Users/jefferysun/esp32/blink/miniprogram"
TARGET="/Users/jefferysun/esp32/env-monitor-wechat"

# 1. 创建目录
echo "📦 创建目标目录..."
rm -rf "$TARGET" 2>/dev/null || true
mkdir -p "$TARGET" && cd "$TARGET"
git init

# 2. 复制文件（排除敏感文件）
echo "📋 复制小程序代码..."
cp "$SOURCE"/{app.js,app.json,app.wxss,project.config.json,project.private.config.json,sitemap.json,package.json,config.local.example.js} .
cp -r "$SOURCE"/config ./config/
cp -r "$SOURCE"/pages ./pages/
cp -r "$SOURCE"/cloudfunctions ./cloudfunctions/
cp -r "$SOURCE"/scripts ./scripts/

# 3. 创建 .gitignore
cat > .gitignore << 'EOF'
# 敏感信息
config.local.js
*config.local.*
credentials.*

# 依赖
node_modules/
miniprogram_npm/

# 开发工具
.miniprogram/
*.log
.DS_Store
app.js.placeholder
EOF

# 4. 创建 README.md
cat > README.md << 'EOF'
# Environment Monitor - WeChat Mini Program 📱

基于 ESP32 的实时环境监测微信小程序。

## 功能特性
- 多传感器数据展示
- 历史曲线分析
- 云函数 + 直连双模式
- 智能降级机制

## 快速开始
\`\`\`bash
git clone https://github.com/Jefferysun7972/env-monitor-wechat.git
cp config.local.example.js config.local.js
# 编辑配置后用微信开发者工具导入
\`\`\`

## 许可证
MIT
EOF

# 5. 创建 package.json
cat > package.json << 'EOF'
{
  "name": "env-monitor-wechat",
  "version": "1.6.1",
  "description": "WeChat Mini Program for ESP32 Environment Monitor",
  "main": "app.js",
  "scripts": {
    "pre-publish": "./scripts/pre-publish-check.sh"
  },
  "keywords": ["wechat", "miniprogram", "esp32", "environment-monitor"],
  "author": "Jefferysun7972",
  "license": "MIT",
  "repository": {
    "type": "git",
    "url": "https://github.com/Jefferysun7972/env-monitor-wechat.git"
  }
}
EOF

# 6. Git 提交
echo "💾 创建 Git 提交..."
git add .
git commit -m "feat: 初始化微信小程序独立仓库 v1.6.1

从 esp32-blink 拆分:
- 完整小程序代码
- 云函数实现
- 传感器配置
- 发布工具和文档"

git branch -M main
git remote add origin "https://github.com/${GITHUB_USER}/${REPO_NAME}.git"

echo ""
echo "✅ 拆分完成！"
echo ""
echo "📍 项目位置: $TARGET"
echo "🔗 GitHub: https://github.com/${GITHUB_USER}/${REPO_NAME}"
echo ""
echo "📋 下一步:"
echo "1. 在 GitHub 创建仓库: $REPO_NAME (Private, 不初始化README)"
echo "2. 执行: git push -u origin main"
echo "3. 执行: git tag -a v1.6.1 -m 'v1.6.1' && git push origin v1.6.1"