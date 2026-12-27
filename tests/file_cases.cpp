// 从 c.txt 抽取 C-FILE-01 至 30，适配 M2 菜单，独立编译。
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

static const std::string WORK = "tests/_abnormal_work";
static const std::string MENU_ERR = "请输入 0 到 11 之间的整数。";
static const std::string COUNT_ERR = "请输入 1 到 9999 之间的整数。";
static const std::string TOTAL_ERR = "请输入 0 到 9999 之间的整数。";
static const std::string ID_ERR = "请输入 1 到 999999 之间的整数。";
static const std::string BAD_FIELD = "编号、名称、类别或库存数量不合法。";
static const std::string OLD_STOCK = "品种 5 | 总量 56 | 已借 24 | 可借 32";

/* ------------------------------ 平台相关的最小文件工具 ------------------------------ */

#ifdef _WIN32
static int makeDir(const std::string &path) { return _mkdir(path.c_str()); }
static int changeDir(const std::string &path) { return _chdir(path.c_str()); }
static bool pathExists(const std::string &path) {
    return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}
static bool isDirectory(const std::string &path) {
    DWORD attr = GetFileAttributesA(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) != 0;
}
static void removeTree(const std::string &path) {
    std::string pattern = path + "\\*";
    WIN32_FIND_DATAA data;
    HANDLE handle = FindFirstFileA(pattern.c_str(), &data);
    if (handle != INVALID_HANDLE_VALUE) {
        do {
            std::string name = data.cFileName;
            if (name == "." || name == "..") continue;
            std::string child = path + "\\" + name;
            if ((data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
                removeTree(child);
            else
                std::remove(child.c_str());
        } while (FindNextFileA(handle, &data));
        FindClose(handle);
    }
    _rmdir(path.c_str());
}
#else
static int makeDir(const std::string &path) { return mkdir(path.c_str(), 0777); }
static int changeDir(const std::string &path) { return chdir(path.c_str()); }
static bool pathExists(const std::string &path) { return access(path.c_str(), F_OK) == 0; }
static bool isDirectory(const std::string &path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}
static void removeTree(const std::string &path) {
    DIR *dir = opendir(path.c_str());
    if (dir != NULL) {
        struct dirent *entry;
        while ((entry = readdir(dir)) != NULL) {
            std::string name = entry->d_name;
            if (name == "." || name == "..") continue;
            std::string child = path + "/" + name;
            if (isDirectory(child))
                removeTree(child);
            else
                std::remove(child.c_str());
        }
        closedir(dir);
    }
    rmdir(path.c_str());
}
#endif

static void writeFile(const std::string &path, const std::string &data) {
    std::ofstream out(path.c_str(), std::ios::out | std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("无法写入文件：" + path);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    if (!out) throw std::runtime_error("写入文件失败：" + path);
}

static std::string readFile(const std::string &path) {
    std::ifstream in(path.c_str(), std::ios::in | std::ios::binary);
    if (!in) return std::string();
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

static void copyFile(const std::string &from, const std::string &to) {
    writeFile(to, readFile(from));
}

static std::string tailText(const std::string &text, std::size_t count) {
    return text.size() <= count ? text : text.substr(text.size() - count);
}

static std::string repeatText(const std::string &unit, int count) {
    std::string result;
    for (int i = 0; i < count; ++i) result += unit;
    return result;
}

static std::string failedRow(int rows) {
    std::ostringstream out;
    out << "加载失败，已完整读取 " << rows << " 行，原数据保留。";
    return out.str();
}

static std::string numberText(int value) {
    std::ostringstream out;
    out << value;
    return out.str();
}

static std::size_t countOf(const std::string &text, const std::string &piece) {
    std::size_t count = 0;
    std::string::size_type pos = 0;
    while ((pos = text.find(piece, pos)) != std::string::npos) {
        ++count;
        pos += piece.size();
    }
    return count;
}

static void requireText(const std::string &out,
                        std::initializer_list<std::string> parts) {
    for (std::initializer_list<std::string>::const_iterator it = parts.begin();
         it != parts.end(); ++it) {
        if (out.find(*it) == std::string::npos) {
            throw std::runtime_error("缺少输出 [" + *it + "]\n实际输出末尾：\n"
                                     + tailText(out, 1800));
        }
    }
}

static void forbidText(const std::string &out,
                       std::initializer_list<std::string> parts) {
    for (std::initializer_list<std::string>::const_iterator it = parts.begin();
         it != parts.end(); ++it) {
        if (out.find(*it) != std::string::npos) {
            throw std::runtime_error("不应出现输出 [" + *it + "]\n实际输出末尾：\n"
                                     + tailText(out, 1800));
        }
    }
}

static void exactly(const std::string &out, const std::string &piece, int expected) {
    std::size_t actual = countOf(out, piece);
    if (actual != static_cast<std::size_t>(expected)) {
        throw std::runtime_error("[" + piece + "] 应出现 " + numberText(expected)
                                 + " 次，实际 " + numberText(static_cast<int>(actual))
                                 + " 次\n" + tailText(out, 1800));
    }
}

/*
 * 子进程通过 cmd.exe / sh 的文件重定向运行根目录的被测程序。
 * 工作目录是 tests/_abnormal_work，因此只使用 ASCII 相对路径，避免 Windows 中文路径
 * 在命令行上的代码页问题；程序内部仍按 UTF-8 处理标准输入输出。
 */
static std::string invoke(const std::string &input) {
    writeFile("in.bin", input);
    std::remove("out.bin");
    std::remove("err.bin");
#ifdef _WIN32
    int rc = std::system("..\\..\\sports.exe < in.bin > out.bin 2> err.bin");
#else
    int rc = std::system("../../sports < in.bin > out.bin 2> err.bin");
#endif
    std::string out = readFile("out.bin");
    std::string err = readFile("err.bin");
    if (rc != 0)
        throw std::runtime_error("被测程序返回非零退出码 " + numberText(rc)
                                 + "\n" + tailText(out, 1500) + "\nSTDERR: " + tailText(err, 400));
    if (!err.empty())
        throw std::runtime_error("标准错误不为空：" + tailText(err, 400));
    return out;
}

static std::string writeFixture(const std::string &name, const std::string &data) {
    writeFile("fixtures/" + name, data);
    return "fixtures/" + name;
}

/* ------------------------------ 用例注册与结果 ------------------------------ */

struct TestCase {
    std::string id;
    std::string group;
    std::string action;
    std::string expected;
    std::function<std::string()> body;
};

struct ResultRow {
    std::string id;
    std::string group;
    std::string action;
    std::string expected;
    std::string observed;
    std::string result;
};

static std::vector<TestCase> &cases() {
    static std::vector<TestCase> all;
    return all;
}

static void addCase(const std::string &id, const std::string &group,
                    const std::string &action, const std::string &expected,
                    const std::function<std::string()> &body) {
    TestCase item;
    item.id = id;
    item.group = group;
    item.action = action;
    item.expected = expected;
    item.body = body;
    cases().push_back(item);
}

/* ------------------------------ 一、菜单与数值输入 ------------------------------ */

static std::string stripPeriod(std::string text) {
    const std::string mark = "。";
    if (text.size() >= mark.size()
        && text.compare(text.size() - mark.size(), mark.size(), mark) == 0)
        text.erase(text.size() - mark.size());
    return text;
}

static void addRejectFile(const std::string &cid, const std::string &action,
                          const std::vector<std::string> &payloads,
                          const std::string &message, int rows = 0) {
    std::string expected = "拒绝并提示“" + message + "”，已读 " + numberText(rows)
                         + " 行，旧表保持 5/56/24/32";
    addCase(cid, "文件读取", action, expected,
            [cid, payloads, message, rows]() -> std::string {
        for (std::size_t i = 0; i < payloads.size(); ++i) {
            std::string rel = writeFixture(
                cid + "_" + numberText(static_cast<int>(i)) + ".txt", payloads[i]);
            std::string out = invoke("7\ndata/items.txt\n7\n" + rel + "\n9\n0\n");
            requireText(out, {message, failedRow(rows), OLD_STOCK, "操作未完成。"});
            exactly(out, "操作成功。", 1);
            exactly(out, "操作未完成。", 1);
        }
        return "拒绝：" + stripPeriod(message) + "；旧表仍为 5/56/24/32";
    });
}

static void addAcceptFile(const std::string &cid, const std::string &action,
                          const std::string &payload, int count,
                          const std::string &stats) {
    std::string expected = "接受并加载 " + numberText(count) + " 种；" + stats;
    addCase(cid, "文件格式", action, expected,
            [cid, payload, count, stats]() -> std::string {
        std::string rel = writeFixture(cid + ".txt", payload);
        std::string out = invoke("7\n" + rel + "\n9\n0\n");
        requireText(out, {"已加载 " + numberText(count) + " 种器材。", stats, "已退出。"});
        forbidText(out, {"加载失败", "操作未完成。"});
        return "接受：已加载 " + numberText(count) + " 种；" + stats;
    });
}

static void buildFileCases() {
    addAcceptFile("C-FILE-01", "文件末行无换行符：101|篮球|球类|3|1",
                  "101|篮球|球类|3|1", 1, "品种 1 | 总量 3 | 已借 1 | 可借 2");
    addAcceptFile("C-FILE-02", "两行数据均用 CRLF 结束",
                  "101|篮球|球类|3|1\r\n102|足球|球类|2|0\r\n", 2,
                  "品种 2 | 总量 5 | 已借 1 | 可借 4");
    addAcceptFile("C-FILE-03", "正常文件开头带 UTF-8 BOM",
                  std::string("\xEF\xBB\xBF") + "101|篮球|球类|3|1\n", 1,
                  "品种 1 | 总量 3 | 已借 1 | 可借 2");
    addAcceptFile("C-FILE-04", "完全空的文件", "", 0,
                  "品种 0 | 总量 0 | 已借 0 | 可借 0");
    addAcceptFile("C-FILE-05", "边界全零：1|零库存|类别|0|0",
                  "1|零库存|类别|0|0\n", 1,
                  "品种 1 | 总量 0 | 已借 0 | 可借 0");
    addAcceptFile("C-FILE-06", "所有上限：编号 999999、名称 63 字节、类别 31 字节、总量/已借 9999",
                  "999999|" + repeatText("名", 21) + "|" + std::string(31, 'a')
                      + "|9999|9999\n", 1,
                  "品种 1 | 总量 9999 | 已借 9999 | 可借 0");

    addRejectFile("C-FILE-07", "仅含一个换行的文件", std::vector<std::string>(1, "\n"),
                  "字段不足五列。");
    addRejectFile("C-FILE-08", "仅含 UTF-8 BOM 的文件",
                  std::vector<std::string>(1, "\xEF\xBB\xBF"), "字段不足五列。");
    {
        std::vector<std::string> payloads;
        payloads.push_back("101|篮球|球类|3|1\n\n");
        addRejectFile("C-FILE-09", "第一行合法，第二行为空行", payloads,
                      "字段不足五列。", 1);
    }
    addRejectFile("C-FILE-10", "缺少一列：101|篮球|球类|3",
                  std::vector<std::string>(1, "101|篮球|球类|3\n"), "字段不足五列。");
    addRejectFile("C-FILE-11", "多出第六列：101|篮球|球类|3|0|X",
                  std::vector<std::string>(1, "101|篮球|球类|3|0|X\n"), "字段超过五列。");
    addRejectFile("C-FILE-12", "编号下界越界：0",
                  std::vector<std::string>(1, "0|篮球|球类|3|0\n"), BAD_FIELD);
    {
        std::vector<std::string> payloads;
        const char *tokens[] = {"1000000", "-1", "+1", " 1", "0x1", "１"};
        for (std::size_t i = 0; i < sizeof(tokens) / sizeof(tokens[0]); ++i)
            payloads.push_back(std::string(tokens[i]) + "|篮球|球类|3|0\n");
        addRejectFile("C-FILE-13", "编号格式非法：1000000、-1、+1、前导空格、0x1、全角１",
                      payloads, "编号或数量格式错误。");
    }
    {
        std::vector<std::string> payloads;
        payloads.push_back(std::string(30, '9') + "|篮球|球类|3|0\n");
        payloads.push_back("101|篮球|球类|12345|0\n");
        payloads.push_back("101|篮球|球类|3|12345\n");
        addRejectFile("C-FILE-14", "数字字段超长溢出：编号/总量/已借分别为 30 位、5 位、5 位整数",
                      payloads, "编号或数量格式错误。");
    }
    addRejectFile("C-FILE-15", "重复编号的十进制写法不同：首行 001，次行 1",
                  std::vector<std::string>(1, "001|篮球|球类|3|0\n1|足球|球类|2|0\n"),
                  "编号 1 重复。", 1);
    addRejectFile("C-FILE-16", "已借量大于总量：101|篮球|球类|2|3",
                  std::vector<std::string>(1, "101|篮球|球类|2|3\n"), BAD_FIELD);
    {
        std::vector<std::string> payloads;
        payloads.push_back("101|篮球|球类|10000|0\n");
        payloads.push_back("101|篮球|球类|9999|10000\n");
        payloads.push_back("101|篮球|球类|3|-1\n");
        payloads.push_back("101|篮球|球类|3|+1\n");
        payloads.push_back("101|篮球|球类|-1|0\n");
        addRejectFile("C-FILE-17", "总量/已借超上限或为负/带符号：10000、-1、+1、3",
                      payloads, "编号或数量格式错误。");
    }
    {
        std::vector<std::string> payloads;
        payloads.push_back("101||球类|3|0\n");
        payloads.push_back("101|   |球类|3|0\n");
        payloads.push_back("101| \t |球类|3|0\n");
        payloads.push_back("101|篮球||3|0\n");
        payloads.push_back("101|篮球| \t |3|0\n");
        addRejectFile("C-FILE-18", "名称为空、仅空格、仅空格和制表符；类别同理",
                      payloads, BAD_FIELD);
    }
    {
        std::vector<std::string> payloads;
        payloads.push_back("101|" + std::string(64, 'a') + "|球类|3|0\n");
        payloads.push_back("101|" + repeatText("名", 22) + "|球类|3|0\n");
        addRejectFile("C-FILE-19", "名称 64 字节（64 个 ASCII 或 22 个汉字）",
                      payloads, BAD_FIELD);
    }
    {
        std::vector<std::string> payloads;
        payloads.push_back("101|篮球|" + std::string(32, 'c') + "|3|0\n");
        payloads.push_back("101|篮球|" + repeatText("类", 11) + "|3|0\n");
        addRejectFile("C-FILE-20", "类别 32 字节（32 个 ASCII 或 11 个汉字）",
                      payloads, BAD_FIELD);
    }
    {
        std::vector<std::string> payloads;
        payloads.push_back("101|　|球类|3|0\n");
        payloads.push_back("101|\x0b|球类|3|0\n");
        payloads.push_back("101|\x0c|球类|3|0\n");
        payloads.push_back(std::string("101|") + "\xC2\x85" + "|球类|3|0\n");
        addRejectFile("C-FILE-21", "名称为全角空格 U+3000、仅 VT、仅 FF、仅 NEL U+0085",
                      payloads, BAD_FIELD);
    }
    {
        std::vector<std::string> payloads;
        payloads.push_back("101|A\tB|球类|3|0\n");
        payloads.push_back(std::string("101|A") + "\x1b" + "B|球类|3|0\n");
        payloads.push_back(std::string("101|A") + "\x7f" + "B|球类|3|0\n");
        addRejectFile("C-FILE-22", "名称夹 ASCII 控制字符：A\\tB、A\\x1bB、A\\x7fB",
                      payloads, BAD_FIELD);
    }
    addRejectFile("C-FILE-23", "名称含孤立 CR：101|A\\rB|球类|3|0",
                  std::vector<std::string>(1, "101|A\rB|球类|3|0\n"), BAD_FIELD);
    {
        std::string payload = "101|A";
        payload.push_back('\0');
        payload += "B|球类|3|0\n";
        addRejectFile("C-FILE-24", "文件内容含 NUL：101|A\\x00B|球类|3|0",
                      std::vector<std::string>(1, payload), "行过长或含有非法空字符。");
    }
    addRejectFile("C-FILE-25", "首行超过长度上限：512 个数字再接五列内容",
                  std::vector<std::string>(1, std::string(512, '1') + "|篮球|球类|3|0\n"),
                  "行过长或含有非法空字符。");
    {
        std::vector<std::string> badNames;
        badNames.push_back("\x80");
        badNames.push_back("\xC0\xAF");
        badNames.push_back("\xE4\xB8");
        badNames.push_back("\xED\xA0\x80");
        badNames.push_back("\xF4\x90\x80\x80");
        badNames.push_back("\xC2\x85");
        badNames.push_back("\xFF");
        badNames.push_back("\xFE");
        std::vector<std::string> payloads;
        for (std::size_t i = 0; i < badNames.size(); ++i)
            payloads.push_back(std::string("101|") + badNames[i] + "|球类|3|0\n");
        addRejectFile("C-FILE-26",
                      "名称含八类非法 UTF-8：孤立续字节、过长编码、截断、代理项、越界码点、C1 控制、FF、FE",
                      payloads, BAD_FIELD);
    }
    addRejectFile("C-FILE-27", "第一行合法，第二行已借大于总量",
                  std::vector<std::string>(1,
                      "101|篮球|球类|3|1\n102|足球|球类|2|3\n"), BAD_FIELD, 1);

    addCase("C-FILE-28", "文件格式",
            "编号带前导零 000101，名称为 🏀篮球，加载后按 101 查询",
            "按数值 101 规范化加载，四字节 UTF-8 正常显示", []() -> std::string {
        std::string rel = writeFixture("C-FILE-28.txt", "000101|🏀篮球|球类|5|2\n");
        std::string out = invoke("7\n" + rel + "\n5\n101\n9\n0\n");
        requireText(out, {"已加载 1 种器材。",
                          "101 | 🏀篮球 | 球类 | 总量 5 | 已借 2 | 可借 3",
                          "品种 1 | 总量 5 | 已借 2 | 可借 3"});
        return "前导零编号规范为 101；四字节 UTF-8 名称加载成功";
    });

    addCase("C-FILE-29", "文件读取", "已有数据时加载不存在的文件 missing.txt",
            "提示打开失败，原 5 种库存完整保留", []() -> std::string {
        std::string out = invoke("7\ndata/items.txt\n7\nmissing.txt\n9\n0\n");
        requireText(out, {"打开失败，请检查文件路径。", "操作未完成。", OLD_STOCK});
        return "不存在文件打开失败，旧表保持 5/56/24/32";
    });

    addCase("C-FILE-30", "文件读取", "旧式 CR-only 行结束的两行数据",
            "不把单独 CR 当换行，整份文件拒绝且旧表保留", []() -> std::string {
        std::string rel = writeFixture("C-FILE-30.txt",
            "101|篮球|球类|3|1\r102|足球|球类|2|0\r");
        std::string out = invoke("7\ndata/items.txt\n7\n" + rel + "\n9\n0\n");
        requireText(out, {"加载失败", "操作未完成。", OLD_STOCK});
        return "仅用 CR 分隔的记录被拒绝，旧表保持不变";
    });
}

/* ------------------------------ 四、库存业务异常与边界 ------------------------------ */

static void resetWork() {
    if (pathExists(WORK)) throw std::runtime_error("测试临时目录已存在，请先检查并移走。");
    if (makeDir(WORK) != 0 || makeDir(WORK + "/data") != 0
        || makeDir(WORK + "/fixtures") != 0)
        throw std::runtime_error("无法创建 tests/_abnormal_work");
    const char *names[] = {"empty.txt", "duplicate.txt", "invalid.txt", "items.txt", "short.txt"};
    for (std::size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        std::string name = names[i];
        copyFile("data/" + name, WORK + "/data/" + name);
    }
    if (changeDir(WORK) != 0) throw std::runtime_error("无法切换到 tests/_abnormal_work");
}

static void writeUtf8File(const std::string &path, const std::string &data) {
#ifdef _WIN32
    int size = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, NULL, 0);
    if (size <= 0) throw std::runtime_error("无法转换报告文件名");
    std::vector<wchar_t> wide(static_cast<std::size_t>(size));
    MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, &wide[0], size);
    std::FILE *fp = _wfopen(&wide[0], L"wb");
    if (fp == NULL) throw std::runtime_error("无法写入报告：" + path);
    std::size_t written = data.empty() ? 0 : std::fwrite(data.data(), 1, data.size(), fp);
    int closeResult = std::fclose(fp);
    if (written != data.size() || closeResult != 0)
        throw std::runtime_error("写入报告失败：" + path);
#else
    writeFile(path, data);
#endif
}

static std::string csvField(const std::string &value) {
    if (value.find_first_of(",\"\r\n") == std::string::npos) return value;
    std::string result = "\"";
    for (std::string::const_iterator it = value.begin(); it != value.end(); ++it) {
        if (*it == '"') result += "\"\"";
        else result.push_back(*it);
    }
    result += "\"";
    return result;
}

static void writeReports(const std::string &directory, const std::vector<ResultRow> &rows) {
    if (!pathExists(directory)) {
        if (makeDir(directory) != 0) throw std::runtime_error("无法创建报告目录：" + directory);
    }
    if (!isDirectory(directory)) throw std::runtime_error("报告路径不是目录：" + directory);
    const std::string csvPath = directory + "/异常数据测试用例.csv";
    const std::string txtPath = directory + "/异常数据测试记录.txt";
    std::string csv = "\xEF\xBB\xBF编号,分类,异常输入或操作,预期结果,实测结果,结论\r\n";
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const ResultRow &r = rows[i];
        csv += csvField(r.id) + "," + csvField(r.group) + "," + csvField(r.action)
             + "," + csvField(r.expected) + "," + csvField(r.observed) + ","
             + csvField(r.result) + "\r\n";
    }
    std::string txt;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const ResultRow &r = rows[i];
        txt += r.id + " " + r.result + " | " + r.action + " | " + r.observed + "\n";
    }
    writeUtf8File(csvPath, csv);
    writeUtf8File(txtPath, txt);
}

static void printUsage(const char *program) {
    std::printf("用法：%s [--report-dir 目录] [--keep-work]\n", program);
    std::printf("在项目根目录运行；可选 --report-dir . 重新生成异常数据测试用例.csv 和异常数据测试记录.txt。\n");
}

int main(int argc, char **argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    bool wantReports = false;
    bool keepWork = false;
    std::string reportDir;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--report-dir" && i + 1 < argc) {
            wantReports = true;
            reportDir = argv[++i];
        } else if (arg == "--keep-work") {
            keepWork = true;
        } else if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            return 0;
        } else {
            printUsage(argv[0]);
            return 2;
        }
    }
#ifdef _WIN32
    const char *exeName = "sports.exe";
#else
    const char *exeName = "sports";
#endif
    if (!pathExists(exeName) || !pathExists("Sports_M2.cbp")
        || !pathExists("tests") || !isDirectory("tests")) {
        std::fprintf(stderr, "请在项目根目录先编译出 %s，再运行本测试。\n", exeName);
        return 2;
    }



    buildFileCases();




    try {
        resetWork();
    } catch (const std::exception &ex) {
        std::fprintf(stderr, "初始化失败：%s\n", ex.what());
        return 2;
    }

    std::vector<ResultRow> rows;
    std::vector<std::string> failureDetails;
    int passed = 0;
    for (std::size_t i = 0; i < cases().size(); ++i) {
        const TestCase &item = cases()[i];
        ResultRow row;
        row.id = item.id;
        row.group = item.group;
        row.action = item.action;
        row.expected = item.expected;
        try {
            row.observed = item.body();
            row.result = "PASS";
            ++passed;
            std::printf("%03d PASS %s | %s\n", static_cast<int>(i + 1),
                        item.id.c_str(), row.observed.c_str());
        } catch (const std::exception &ex) {
            row.observed = ex.what();
            std::string::size_type newline = row.observed.find('\n');
            row.result = "FAIL";
            std::printf("%03d FAIL %s | %s\n", static_cast<int>(i + 1),
                        item.id.c_str(), row.observed.substr(0, newline).c_str());
            failureDetails.push_back("--- " + item.id + " ---\n" + row.observed);
        } catch (...) {
            row.observed = "未知异常";
            row.result = "FAIL";
            std::printf("%03d FAIL %s | 未知异常\n", static_cast<int>(i + 1), item.id.c_str());
            failureDetails.push_back("--- " + item.id + " ---\n未知异常");
        }
        rows.push_back(row);
    }
    int exitCode = failureDetails.empty() ? 0 : 1;
    std::printf("\n合计 %d 项：PASS %d，FAIL %d\n", static_cast<int>(cases().size()),
                passed, static_cast<int>(cases().size()) - passed);

    if (changeDir("../..") != 0) {
        std::fprintf(stderr, "无法返回项目根目录，临时目录位于 %s\n", WORK.c_str());
        return 2;
    }
    if (wantReports) {
        try {
            writeReports(reportDir, rows);
            std::printf("已写出测试用例与记录到：%s\n", reportDir.c_str());
        } catch (const std::exception &ex) {
            std::fprintf(stderr, "写报告失败：%s\n", ex.what());
            exitCode = 2;
        }
    }
    if (!keepWork) removeTree(WORK);

    if (!failureDetails.empty()) {
        std::printf("\n失败详情：\n");
        for (std::size_t i = 0; i < failureDetails.size(); ++i)
            std::printf("%s\n", failureDetails[i].c_str());
    }
    return exitCode;
}