# ECS 手工部署清单

本地成果已打包为 `pix_v9_site_deploy.zip`。用户在 ECS 上自行操作。以下命令以 Nginx/Linux 为例，必须先通过服务器实际配置确定站点目录；不要直接把示例路径当成真实路径。

## 对应你当前的 Nginx 配置

你现有的 `location ^~ /nameplate/ { alias /home/zhangke/nameplate/; ... }` 已把 `/nameplate/pix/` 映射到 `/home/zhangke/nameplate/pix/`。PIX 页面不需要独立的 `location`。后续柜型可并列放在 `/home/zhangke/nameplate/<柜型>/`，各有自己的 `index.html`。请确保这些目录名与二维码 URL 一致。

建议在同一个 `server` 块中保留原配置，并增加不带尾斜杠的 PIX 入口重定向：

```nginx
location = /nameplate {
    return 301 /nameplate/;
}

location = /nameplate/pix {
    return 301 /nameplate/pix/;
}

location ^~ /nameplate/ {
    alias /home/zhangke/nameplate/;
    index index.html;
    charset utf-8;
    autoindex off;
    add_header Cache-Control "no-cache";
    add_header X-Content-Type-Options "nosniff";
}
```

部署后的关键结构：

```text
/home/zhangke/nameplate/
├── pix/
│   ├── index.html
│   ├── styles.css
│   ├── home.css
│   ├── app.mjs
│   ├── data.mjs
│   ├── home-assets.mjs
│   ├── assets/pix-cabinet.webp
│   ├── tools/rma_demo/snapshot.mjs
│   └── web/versions/pix-demo-20261211-v9/...
└── <其他柜型>/index.html
```

不要将 `ecs_web` 目录自身作为 `pix/` 的子目录，也不要把提示词、测试和原始交接压缩包解压到公网站点。只部署 `pix_v9_site_deploy.zip`。

## 针对当前路径的复制命令

将 `pix_v9_site_deploy.zip` 上传到 `/home/zhangke/`（站点目录外），再在 ECS 执行：

```sh
SITE_DIR=/home/zhangke/nameplate/pix
STAGE_DIR=/home/zhangke/pix_v9_stage
BACKUP_DIR="/home/zhangke/pix_backup_$(date +%Y%m%d_%H%M%S)"

mkdir -p "$STAGE_DIR"
unzip -q /home/zhangke/pix_v9_site_deploy.zip -d "$STAGE_DIR"
test -f "$STAGE_DIR/index.html" && test -f "$STAGE_DIR/app.mjs"
test -f "$STAGE_DIR/web/versions/pix-demo-20261211-v9/manifest.json"

if test -d "$SITE_DIR"; then cp -a "$SITE_DIR" "$BACKUP_DIR"; fi
mkdir -p "$SITE_DIR"
cp -a "$STAGE_DIR"/. "$SITE_DIR"/
chmod -R a+rX "$SITE_DIR"
```

如目录由 root 管理，给写入类命令加 `sudo`；不要改变同级其他柜型目录。先运行 `sudo nginx -t`，通过后运行 `sudo systemctl reload nginx`（只有修改 Nginx 配置时才需要 reload；仅替换静态文件通常不需要）。使用 `curl -I` 检查 `/nameplate/pix/app.mjs` 的 `Content-Type` 为 JavaScript MIME 类型；若不是，在服务器的 `mime.types` 中为现有 JavaScript 类型补上 `mjs` 扩展，再 `nginx -t` 和 reload。`nosniff` 会使错误 MIME 的模块脚本被浏览器拒绝。

### 页面停在“正在读取设备档案”：`.mjs` MIME 修复

2026-12-14 对线上 URL 的只读检查显示，`app.mjs`、`data.mjs` 和 `tools/pix_demo/snapshot.mjs` 都返回 HTTP 200，但 `Content-Type: application/octet-stream`。浏览器不执行这些模块，页面因此停在初始加载文案。

在 ECS 上先确认 Nginx 实际包含哪个 `mime.types` 文件：

```sh
sudo nginx -T 2>/dev/null | grep -n -E 'mime.types|javascript'
```

若使用 `/etc/nginx/mime.types`，先备份它，再编辑其中**已有**的 JavaScript 类型行，把 `mjs` 加到 `js` 后面。例如：

```nginx
application/javascript  js mjs;
```

如果现有行为是 `text/javascript  js;`，则改为 `text/javascript  js mjs;`。不要新增第二条重复的 `js` 映射，也不要把整个 `location` 的默认类型改成 JavaScript，否则 HTML、CSS 和 JSON 的类型会出错。

```sh
sudo cp -a /etc/nginx/mime.types "/etc/nginx/mime.types.bak.$(date +%Y%m%d_%H%M%S)"
sudo nano /etc/nginx/mime.types
sudo nginx -t && sudo systemctl reload nginx

curl -I http://127.0.0.1:8080/nameplate/pix/app.mjs
curl -I http://127.0.0.1:8080/nameplate/pix/data.mjs
curl -I http://127.0.0.1:8080/nameplate/pix/tools/rma_demo/snapshot.mjs
```

三项均须返回 JavaScript MIME 类型（推荐 `text/javascript`，`application/javascript` 也能用于当前浏览器）。然后在浏览器强制刷新页面。若仍有错误，检查下一条 Console/Network 报错与对应 URL 的 HTTP 状态。

## 1. 核对现状和备份

```sh
sudo nginx -T | grep -n -A12 -B5 'nameplate/pix'
```

确认 `/nameplate/pix/` 所映射的实际目录、运行用户、权限和是否有反向代理后，设置 `SITE_DIR`。示例：

```sh
SITE_DIR='/实际/站点目录/nameplate/pix'
test -f "$SITE_DIR/index.html" || { echo '站点目录不正确'; exit 1; }
BACKUP_DIR="${SITE_DIR}.backup.$(date +%Y%m%d-%H%M%S)"
sudo cp -a "$SITE_DIR" "$BACKUP_DIR"
```

## 2. 暂存与核对

将 `pix_v9_site_deploy.zip` 上传至自己的 ECS 临时目录。只需部署该压缩包，不要上传整个 `ecs_web` 目录。

```sh
STAGE_DIR="${SITE_DIR}.v9.stage"
sudo mkdir -p "$STAGE_DIR"
sudo unzip -q pix_v9_site_deploy.zip -d "$STAGE_DIR"
test -f "$STAGE_DIR/index.html"
test -f "$STAGE_DIR/web/versions/pix-demo-20261211-v9/manifest.json"
test -f "$STAGE_DIR/tools/rma_demo/snapshot.mjs"
```

核对目录权限与 Web 服务用户读取权限。在原站点配置允许的前提下，先用临时映射或本机 `curl` 检查暂存目录。确认后使用服务器现有发布方式切换 `/nameplate/pix/` 到暂存目录；若是目录式部署，可在维护窗口使用原子改名，但必须结合现有配置确定顺序。

## 3. 上线后验收

扫码固定 URL `http://106.15.190.13:8080/nameplate/pix/`，在手机浏览器确认：

- 无参数：健康 98，T08 B 相断路器下触臂 61.0 °C、温升 37.1 K、阈值 48.3 °C，1 条活动告警。
- `?s=normal`：健康 98，T08 36.0 °C，无活动告警。
- `?k=2`：T08 61.4 °C、温升 37.5 K。
- `?lang=en`：文字变为英文，事实不变。
- `?s=bad`：明确错误提示。
- 二级页、历史周期切换、报告波形与 PRPD、原始媒体数据均可打开。

回退时按原发布方式将 `/nameplate/pix/` 指回 `BACKUP_DIR`，再复测固定 URL。不要覆盖或删除备份中的原页面。
