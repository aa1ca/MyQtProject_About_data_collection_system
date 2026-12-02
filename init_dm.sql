-- ============================================================
-- 达梦 DM8 初始化 + 冒烟测试脚本
-- 用途：
--   1) 创建应用专用账号 DATATEST（应用不用 SYSDBA 直连）
--   2) 预建 6 张数据表 + 时间索引（应用启动时也会自动建表，但无索引）
--   3) 用与 database.cpp 完全相同的 SQL 做冒烟测试，装完库即可验证方言全通
-- 执行方式：SYSDBA 登录「DM 管理工具」（安装自带的 GUI，粘贴执行无乱码问题）
--   整段粘贴执行；DATATEST 密码与 database.cpp 连接串保持一致
-- ============================================================

-- ---------- 1. 账号 ----------
CREATE USER DATATEST IDENTIFIED BY "Dameng123456";
GRANT RESOURCE TO DATATEST;   -- 建表/写数据权限
-- 若用 DATATEST 登录时提示无权限，再补一句：GRANT CREATE SESSION TO DATATEST;

-- ---------- 2. 建表 + 时间索引（列结构与 database.cpp 的建表语句一致） ----------
CREATE TABLE DATATEST."滑块速度数据" (
    "时间"     VARCHAR(50),
    "滑块速度1" TEXT,
    "滑块速度2" TEXT,
    "滑块速度3" TEXT,
    "滑块速度4" TEXT );
CREATE INDEX DATATEST.IDX_SSV_TIME ON DATATEST."滑块速度数据"("时间");

CREATE TABLE DATATEST."滑块位移数据" (
    "时间"     VARCHAR(50),
    "滑块位移1" TEXT,
    "滑块位移2" TEXT,
    "滑块位移3" TEXT,
    "滑块位移4" TEXT );
CREATE INDEX DATATEST.IDX_SSW_TIME ON DATATEST."滑块位移数据"("时间");

CREATE TABLE DATATEST."打击力数据" (
    "时间"    VARCHAR(50),
    "打击力1" TEXT,
    "打击力2" TEXT,
    "打击力3" TEXT,
    "打击力4" TEXT );
CREATE INDEX DATATEST.IDX_DJL_TIME ON DATATEST."打击力数据"("时间");

CREATE TABLE DATATEST."电机振动数据" (
    "时间"     VARCHAR(50),
    "电机振动1" TEXT,
    "电机振动2" TEXT );
CREATE INDEX DATATEST.IDX_DJZD_TIME ON DATATEST."电机振动数据"("时间");

CREATE TABLE DATATEST."碟簧位移数据" (
    "时间"      VARCHAR(50),
    "碟簧位移1" TEXT, "碟簧位移2" TEXT, "碟簧位移3" TEXT, "碟簧位移4" TEXT,
    "碟簧位移5" TEXT, "碟簧位移6" TEXT, "碟簧位移7" TEXT, "碟簧位移8" TEXT,
    "碟簧位移9" TEXT, "碟簧位移10" TEXT, "碟簧位移11" TEXT, "碟簧位移12" TEXT,
    "碟簧位移13" TEXT, "碟簧位移14" TEXT, "碟簧位移15" TEXT, "碟簧位移16" TEXT );
CREATE INDEX DATATEST.IDX_DH_TIME ON DATATEST."碟簧位移数据"("时间");

CREATE TABLE DATATEST."油压数据" (
    "时间"  VARCHAR(50),
    "油压1" TEXT,
    "油压2" TEXT,
    "油压3" TEXT,
    "油压4" TEXT );
CREATE INDEX DATATEST.IDX_YY_TIME ON DATATEST."油压数据"("时间");

CREATE TABLE DATATEST."螺母温度数据" (
    "时间"      VARCHAR(50),
    "螺母温度1" TEXT );
CREATE INDEX DATATEST.IDX_LMWD_TIME ON DATATEST."螺母温度数据"("时间");

-- 报警阈值配置（超限报警判据）：应用首次启动自动预置 34 行默认值，设置页可改
CREATE TABLE DATATEST."报警阈值配置" (
    "序号"  INTEGER,
    "通道名" VARCHAR(50),
    "上限"  VARCHAR(20),
    "下限"  VARCHAR(20),
    "启用"  VARCHAR(2) );

-- ---------- 3. 冒烟测试（与应用真实写入/查询相同的 SQL 形态） ----------
-- 3.1 模拟写入（真实数据每通道是数千个浮点数的逗号串，此处缩短）
INSERT INTO DATATEST."滑块速度数据" VALUES
    ('2026-11-18 10:00:00.000', '0.11,0.22,0.33', '1.11,1.22', '2.11,2.22', '3.11,3.22');
INSERT INTO DATATEST."滑块速度数据" VALUES
    ('2026-11-18 10:00:02.500', '0.44,0.55', '1.33', '2.33,2.44', '3.33');

-- 3.2 回放窗口查询（queryStrike 的等价 SQL：圈出 (ts-8s, ts]，应命中 2 条）
SELECT "时间" FROM DATATEST."滑块速度数据"
 WHERE "时间" > '2026-11-18 09:59:55.500' AND "时间" <= '2026-11-18 10:00:03.500';

-- 3.3 计数（queryList 第一步，应返回 2）
SELECT COUNT(*) FROM DATATEST."滑块速度数据"
 WHERE "时间" BETWEEN '2026-11-18 00:00:00.000' AND '2026-11-18 23:59:59.999';

-- 3.4 分页（queryList 第二步，达梦 LIMIT/OFFSET 方言，第 1 页每页 1 行，应返回最早 1 条）
SELECT "时间" FROM DATATEST."滑块速度数据"
 WHERE "时间" BETWEEN '2026-11-18 00:00:00.000' AND '2026-11-18 23:59:59.999'
 ORDER BY "时间" LIMIT 1 OFFSET 0;

-- 3.5 清理测试数据
DELETE FROM DATATEST."滑块速度数据" WHERE "时间" LIKE '2026-11-18 10:00%';
COMMIT;
