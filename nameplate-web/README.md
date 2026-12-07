# 开关柜铭牌网页

`dist/index.html` 是无需后端和数据库的静态页面。链接格式为 `http://106.15.190.13:8080/nameplate/index.html?cabinet=AH02`，支持 `AH01` 至 `AH10`。页面中的柜名对应现有 POI-MV MCP；十面柜暂时共用用户提供的铭牌参数。

当前页面已部署到 ECS/Nginx，访问地址为 `http://106.15.190.13:8080/nameplate/index.html?cabinet=AH02`。更换柜号时将 `AH02` 改为 `AH01` 至 `AH10`。如需重新部署，可把 `dist/index.html` 上传为 ECS 上的 `/srv/nameplate/index.html`，并将 `nginx.location.conf` 中的 `location` 块加入现有对公网开放的 `server` 块。执行 `nginx -t` 确认配置有效后再重载 Nginx。

板级源码 `main/boards/alientek/atk-dnesp32s3/atk_dnesp32s3.cc` 中的 `kNameplateUrl` 已对应当前 ECS 地址。若以后更换公网地址，需要同时更新此常量并重新编译烧录。

