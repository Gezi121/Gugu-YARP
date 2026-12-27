# YARP 解密方式对比调研(TWRP / 橙狐 / 同 SoC 第三方树)— 2026-10-31

> 目标:为 YARP TB322FC(SM8750P,OPPO SPU 架构)的"快速、通用化解密"提供对标依据。
> 参考:refs/ 下的本地克隆树 + 会话 b8620fd7 对官方 sm8850 YARP 树的调研结论。

## 一、各参考树的解密方式

### 1. ofrp_device_xiaomi_sm8750_bixi(SM8750 同 SoC,OFRP)

- `init.recovery.qcom.rc` 只 `start vendor.qseecomd` + `start vendor.gatekeeper_default`
- **无 keymint、无 weaver、无 SPU 链** → 它是不解密 recovery(和 C16 橙狐同定位)
- 亮点:注释了 TWRP 电池监控的 HIDL 2.0 探测死循环处理——**每秒轮询 servicemanager
  的探测循环会拖慢 UI**,我们如果出现类似探测应同样压制

### 2. android_device_TB322FC_recovery(同机型第三方树)

- 带全套 SPU HAL 二进制(weaver-service-spu-qti、keymint-spu-qti、gatekeeper-spu-qti)
- **但没有 spdaemon / sec_nvm**,rc 里裸 `start vendor.spu_weaver`
- 判定:**SPU 用户态链缺失 → spcom 无人应答 → weaver 必挂 → 解密必败**(与 C16 橙狐
  "通用但不解密"同效)。单 commit("乱七八糟的修改"),无实测解密证据
- **教训:SM8750P 的 SPU weaver 解密,HAL 二进制只是冰山一角;spdaemon/sec_nvm/persist
  编排才是主体**。这就是我们的 fox_spu_bringup.sh 存在的理由

### 3. 官方 sm8850 YARP 树(会话调研)

- 三层架构:①HAL+VINTF 按 vendor 原生目录进 ramdisk(odm/etc/init + odm/etc/vintf);
  ②variant-script 按 SKU 探测切换 weaver 实现(nxp/thales/goodix);③解密链极简
- SM8850 的 SPU 不需要 spdaemon/sec_nvm 编排——**它的"简单"是 SoC 红利,不可直接搬**

### 4. TWRP / 橙狐 A15/A16 通用机制(源码已核实)

- `init` 原生扫描 `/odm/etc/init`(init.cpp:351),在 `/vendor/etc/init` 之后;
  同名 service **先定义者胜**(service_parser.cpp:700)——odm/vendor 双副本会静默失效
- recovery 的 servicemanager 用 `VintfObjectRecovery`,**只读 /system/etc/vintf/**——
  vendor/odm 侧 vintf fragment 对 recovery 注册无效,必须静态声明在 system 侧
  (我们当前做法正确;官方树的 odm/etc/vintf 只是给 first-stage 挂载后的原生 init 用)

## 二、结论:通用化的四个已落地/待落地支柱

| 支柱 | 状态 |
|---|---|
| 解密失败优雅降级(`twrp.spu.failed`,不卡死,可刷机/sideload) | ✅ fd58485 |
| SPU 编排幂等 + 并行等待 + 轮询(0.25s poll 替代固定 sleep) | ✅ fd58485 |
| VINTF:vendor 原生 fragment 存档(`cloud/vendor_vintf_fragments/`)+ system 侧静态声明 | ✅;动态化(运行时生成)为后续方向 |
| Release 打包(tag → GitHub Release,镜像+SHA256SUMS+verification.json) | ✅ y700-yarp-build@10bab31(workflow 推送待 workflow scope;release 创建走 CLI) |

## 三、解密速度的下一步数据点

- 现状:CE 解密 ~20s(spcom 等待 + sec_nvm 0.25s poll + spdaemon 重试 + weaver)
- 待采集:一次完整 recovery boot 的 `fox_spu.log` 时间线(各阶段实际耗时),
  找剩余大头;候选优化:spcom devnode 出现时机提前(内核模块加载点)、
  sec_nvm/spdaemon 与 keymint-qti 并行化(现在串行依赖是否必要)
