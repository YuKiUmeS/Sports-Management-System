/* M3 整合版：沿用 A、B 的菜单与增删改查，AI 辅助接入存储、校验、借还、排序与预警。 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <limits.h>
#ifdef _WIN32
#include <windows.h>
#endif

typedef struct Node {
    int id;
    char name[64];
    char category[32];
    int total;
    int out;
    struct Node *next;
} Node;

/* 统一显示库存，可借数量随借还情况实时计算。 */
static void showItem(const Node *p)
{
    printf("%d | %s | %s | 总量 %d | 已借 %d | 可借 %d\n",
           p->id, p->name, p->category,
           p->total, p->out, p->total - p->out);
}

/* 复用 B4 的遍历逻辑。name 为空指针时显示全部，否则显示名称包含关键字的器材。 */
static int showItems(const Node *head, const char *name)
{
    const Node *p = head->next;  // 跳过头结点
    int count = 0;

    while (p != NULL) {
        if (name == NULL || strstr(p->name, name) != NULL) {
            showItem(p);
            ++count;
        }
        p = p->next;
    }
    return count;
}

void showAll(const Node *head)
{
    if (showItems(head, NULL) == 0)
        puts("暂无器材信息。");
}


/* 解码 UTF-8，拒绝无效编码、控制字符和纯空白字段。 */
static int validField(const char *text, size_t cap)
{
    const unsigned char *s=(const unsigned char *)text;
    int visible=0;
    if (strlen(text)>=cap) return 0;
    while (*s) {
        unsigned cp=*s++, min=0;
        int n;
        if (cp<128) n=0;
        else if (cp>=194 && cp<=223) { n=1; cp&=31; min=128; }
        else if (cp>=224 && cp<=239) { n=2; cp&=15; min=2048; }
        else if (cp>=240 && cp<=244) { n=3; cp&=7; min=65536; }
        else return 0;
        while (n--) {
            if ((*s & 192)!=128) return 0;
            cp=(cp<<6) | (*s++ & 63);
        }
        if (cp<min || cp>0x10ffff || (cp>=0xd800 && cp<=0xdfff)
            || cp<32 || (cp>=127 && cp<=159) || cp=='|') return 0;
        if (cp!=32 && cp!=0x3000 && cp!=0xa0 && !(cp>=0x2000 && cp<=0x200a))
            visible=1;
    }
    return visible;
}

/* ---------- 输入辅助函数 ---------- */

/*
 * 读取一行到 buf。
 * 返回值：1 成功，0 输入结束(EOF)，-1 包含空字符或输入过长（已丢弃该行剩余内容）
 */
static int bReadLine(char *buf, size_t size)
{
    size_t len = 0;
    int ch, bad = 0;
    while ((ch = getchar()) != EOF && ch != '\n') {
        if (!ch || len + 1 >= size) bad = 1;
        else buf[len++] = (char)ch;
    }
    if (bad) return -1;
    if (ch == EOF && !len) return 0;
    if (len && buf[len-1] == '\r') --len;
    buf[len] = '\0';
    return 1;
}

/* 去掉字符串首尾的空白字符 */
static void bTrim(char *text)
{
    char *start = text;
    size_t len;

    while (*start != '\0' && isspace((unsigned char)*start))
        start++;
    if (start != text)
        memmove(text, start, strlen(start) + 1);

    len = strlen(text);
    while (len > 0 && isspace((unsigned char)text[len - 1]))
        text[--len] = '\0';
}

/* 解析整数；只接受一个合法的十进制整数，后面不能有多余字符 */
static int bParseInt(const char *text, int *value)
{
    char *end = NULL;
    long n;

    errno = 0;
    n = strtol(text, &end, 10);
    if (end == text)
        return 0;
    while (*end != '\0' && isspace((unsigned char)*end))
        end++;
    if (*end != '\0')
        return 0;
    if (errno == ERANGE || n < INT_MIN || n > INT_MAX)
        return 0;

    *value = (int)n;
    return 1;
}

/* 反复提示，直到读入一个合法整数或输入结束 */
static int bReadInt(const char *prompt, int *value)
{
    char line[256];

    for (;;) {
        int r;
        printf("%s", prompt);
        fflush(stdout);
        r = bReadLine(line, sizeof line);
        if (r == 0) {
            printf("\n");
            return 0;
        }
        if (r < 0) {
            printf("输入过长或包含空字符，请重新输入。\n");
            continue;
        }
        bTrim(line);
        if (strcmp(line, "#") == 0) {
            printf("已取消本次操作。\n");
            return 0;
        }
        if (!bParseInt(line, value)) {
            printf("请输入有效的整数。\n");
            continue;
        }
        return 1;
    }
}

/* 读取正整数（例如器材编号），输入非法时自动重试 */
static int bPromptPositiveInt(const char *prompt, const char *fieldName, int *value)
{
    for (;;) {
        if (!bReadInt(prompt, value))
            return 0;
        if (*value > 0 && *value <= 999999)
            return 1;
        printf("%s须在 1 到 999999 之间，请重新输入。\n", fieldName);
    }
}

/* 读取非负整数（例如器材数量），输入非法时自动重试 */
static int bPromptNonNegativeInt(const char *prompt, const char *fieldName, int *value)
{
    for (;;) {
        if (!bReadInt(prompt, value))
            return 0;
        if (*value >= 0 && *value <= 9999)
            return 1;
        printf("%s须在 0 到 9999 之间，请重新输入。\n", fieldName);
    }
}

/*
 * 读取名称/类别等文本。
 * 返回值：1 成功，0 输入结束。
 * allowKeep 为 1 时，直接回车表示保留 value 中原有的内容。
 */
static int bPromptText(const char *prompt, const char *fieldName,
                       char *value, size_t valueSize, int allowKeep)
{
    char line[256];

    for (;;) {
        int r;
        printf("%s", prompt);
        fflush(stdout);
        r = bReadLine(line, sizeof line);
        if (r == 0) {
            printf("\n");
            return 0;
        }
        if (r < 0) {
            printf("输入过长或包含空字符，请重新输入。\n");
            continue;
        }

        bTrim(line);
        if (strcmp(line, "#") == 0) {
            printf("已取消本次操作。\n");
            return 0;
        }
        if (line[0] == '\0') {
            if (allowKeep)
                return 1;
            printf("%s不能为空，请重新输入。\n", fieldName);
            continue;
        }
        if (strchr(line, '|') != NULL || strchr(line, '\n') != NULL ||
            strchr(line, '\r') != NULL) {
            printf("%s不能包含竖线“|”或换行符，请重新输入。\n", fieldName);
            continue;
        }
        if (strlen(line) >= valueSize) {
            printf("%s过长，请重新输入。\n", fieldName);
            continue;
        }

        if (!validField(line,valueSize)) { puts("包含非法字符或全为空白。"); continue; }
        strcpy(value, line);
        return 1;
    }
}

/* 按编号查找器材，返回结点指针；找不到返回 NULL */
static Node *bFindById(Node *head, int id)
{
    Node *p = head->next;

    while (p != NULL) {
        if (p->id == id)
            return p;
        p = p->next;
    }
    return NULL;
}

/* 询问是否确认：只有输入 单个 y 或 Y才视为确认，其余输入均视为取消 */
static int bConfirm(const char *prompt)
{
    char line[64];
    int r;

    printf("%s", prompt);
    fflush(stdout);
    r = bReadLine(line, sizeof line);
    if (r == 0) {
        printf("\n");
        return 0;
    }
    if (r < 0)
        return 0;
    bTrim(line);
    return !strcmp(line,"y") || !strcmp(line,"Y");
}

/* ---------- 组员 B 负责的功能 ---------- */

/* 新增器材：编号唯一且为正整数，新器材已借出数量为 0 */
int appendItem(Node *,int,const char *,const char *,int,int);
int add(Node *head)
{
    int id;
    int total;
    char name[64];
    char category[32];


    printf("\n===== 新增器材 =====\n");
    printf("提示：在任意输入处单独输入 # 可取消本次操作。\n");

    for (;;) {
        if (!bPromptPositiveInt("请输入器材编号（正整数）：", "器材编号", &id))
            return 0;
        if (bFindById(head, id) != NULL) {
            printf("器材编号 %d 已存在，请重新输入。\n", id);
            continue;
        }
        break;
    }

    if (!bPromptText("请输入器材名称：", "器材名称", name, sizeof name, 0))
        return 0;
    if (!bPromptText("请输入器材类别：", "器材类别", category, sizeof category, 0))
        return 0;

    if (!bPromptNonNegativeInt("请输入器材总数量（非负整数）：",
                               "器材总数量", &total))
        return 0;

    printf("即将新增：编号 %d，名称 %s，类别 %s，总数 %d，已借出 0，可借 %d。\n",
           id, name, category, total, total);
    if (!bConfirm("确认新增？(y/N)：")) {
        printf("已取消新增，未修改器材信息。\n");
        return 0;
    }

    if (!appendItem(head,id,name,category,total,0)) return 0;
    puts("新增器材成功。");
    return 1;
}

/* 删除器材：存在未归还器材时禁止删除 */
int removeItem(Node *head)
{
    int id;
    Node *prev;
    Node *cur;

    printf("\n===== 删除器材 =====\n");
    printf("提示：在任意输入处单独输入 # 可取消本次操作。\n");

    if (!bPromptPositiveInt("请输入要删除的器材编号（正整数）：",
                            "器材编号", &id))
        return 0;

    prev = head;
    cur = head->next;
    while (cur != NULL && cur->id != id) {
        prev = cur;
        cur = cur->next;
    }

    if (cur == NULL) {
        printf("未找到编号为 %d 的器材。\n", id);
        return 0;
    }
    if (cur->out > 0) {
        printf("编号 %d 的器材尚有 %d 件未归还，不能删除。\n",
               cur->id, cur->out);
        return 0;
    }

    printf("即将删除：编号 %d，名称 %s，类别 %s，总数 %d，已借出 %d，可借 %d。\n",
           cur->id, cur->name, cur->category,
           cur->total, cur->out, cur->total - cur->out);
    if (!bConfirm("确认删除？(y/N)：")) {
        printf("已取消删除，器材信息保持不变。\n");
        return 0;
    }

    prev->next = cur->next;
    printf("已删除器材：编号 %d，名称 %s。\n", cur->id, cur->name);
    free(cur);
    return 1;
}

/*
 * 修改器材：
 * - 编号是唯一标识，不在这里修改；
 * - 可修改名称、类别和总数量，直接回车表示保留原值；
 * - 已借出数量由借出/归还功能维护，不能直接修改；
 * - 修改后的总数量不能小于已借出数量。
 */
int edit(Node *head)
{
    int id;
    int newTotal;
    char newName[64];
    char newCategory[32];
    Node *target;
    char line[256];

    printf("\n===== 修改器材 =====\n");
    printf("提示：在任意输入处单独输入 # 可取消本次操作。\n");

    if (!bPromptPositiveInt("请输入要修改的器材编号（正整数）：",
                            "器材编号", &id))
        return 0;

    target = bFindById(head, id);
    if (target == NULL) {
        printf("未找到编号为 %d 的器材，无法修改。\n", id);
        return 0;
    }

    printf("当前信息：编号 %d，名称 %s，类别 %s，总数 %d，已借出 %d，可借 %d。\n",
           target->id, target->name, target->category,
           target->total, target->out, target->total - target->out);
    printf("说明：编号不可修改，已借出数量由借出/归还功能维护。\n");

    strcpy(newName, target->name);
    strcpy(newCategory, target->category);
    newTotal = target->total;

    if (!bPromptText("请输入新的器材名称（直接回车保留原名称）：",
                     "器材名称", newName, sizeof newName, 1))
        return 0;
    if (!bPromptText("请输入新的器材类别（直接回车保留原类别）：",
                     "器材类别", newCategory, sizeof newCategory, 1))
        return 0;

    for (;;) {
        int candidate;
        int r;

        printf("请输入新的总数量（非负整数，直接回车保留原数量）：");
        fflush(stdout);
        r = bReadLine(line, sizeof line);
        if (r == 0) {
            printf("\n");
            return 0;
        }
        if (r < 0) {
            printf("输入过长或包含空字符，请重新输入。\n");
            continue;
        }

        bTrim(line);
        if (strcmp(line, "#") == 0) {
            printf("已取消本次操作。\n");
            return 0;
        }
        if (line[0] == '\0')
            break;

        if (!bParseInt(line, &candidate)) {
            printf("请输入有效的整数。\n");
            continue;
        }
        if (candidate < 0 || candidate > 9999) {
            printf("器材总数量须在 0 到 9999 之间，请重新输入。\n");
            continue;
        }
        if (candidate < target->out) {
            printf("总数量不能小于已借出数量 %d，请重新输入。\n", target->out);
            continue;
        }

        newTotal = candidate;
        break;
    }

    if (strcmp(newName, target->name) == 0 &&
        strcmp(newCategory, target->category) == 0 &&
        newTotal == target->total) {
        printf("未做任何修改。\n");
        return 0;
    }

    printf("修改前：编号 %d，名称 %s，类别 %s，总数 %d，已借出 %d，可借 %d。\n",
           target->id, target->name, target->category,
           target->total, target->out, target->total - target->out);
    printf("修改后：编号 %d，名称 %s，类别 %s，总数 %d，已借出 %d，可借 %d。\n",
           target->id, newName, newCategory,
           newTotal, target->out, newTotal - target->out);
    if (!bConfirm("确认保存修改？(y/N)：")) {
        printf("已取消修改，原器材信息保持不变。\n");
        return 0;
    }

    strcpy(target->name, newName);
    strcpy(target->category, newCategory);
    target->total = newTotal;

    printf("修改成功：编号 %d，名称 %s，类别 %s，总数 %d，已借出 %d，可借 %d。\n",
           target->id, target->name, target->category,
           target->total, target->out, target->total - target->out);
    return 1;
}

/* 按唯一编号查询，复用增删改模块的输入校验和查找逻辑。 */
void find(Node *head)
{
    int id;
    const Node *item;

    if (!bPromptPositiveInt("请输入器材编号（# 取消）：", "器材编号", &id))
        return;

    item = bFindById(head, id);
    if (item == NULL) {
        printf("未找到编号为 %d 的器材。\n", id);
        return;
    }
    puts("查询成功，找到 1 条记录。");
    showItem(item);
}

/* 按名称关键字查询。不同编号可以同名，按链表顺序显示全部结果。 */
void search(const Node *head)
{
    char name[sizeof head->name];
    int count;

    if (!bPromptText("请输入名称关键字（# 取消）：", "器材名称",
                     name, sizeof name, 0))
        return;

    count = showItems(head, name);
    if (count == 0)
        printf("未找到名称包含“%s”的器材。\n", name);
    else
        printf("查询成功，共找到 %d 条记录。\n", count);
}

int validItem(int id,const char *name,const char *category,int total,int out) {
    return id>=1 && id<=999999 && total>=0 && total<=9999 && out>=0 && out<=total
        && validField(name,64) && validField(category,32);
}

/* 新增与读入共用尾插，读入时保留历史借出量。 */
int appendItem(Node *head,int id,const char *name,const char *category,int total,int out) {
    if (!validItem(id,name,category,total,out)) {
        puts("编号、名称、类别或库存数量不合法。");
        return 0;
    }
    Node *tail=head;
    while (tail->next) {
        tail=tail->next;
        if (tail->id==id) {
            printf("编号 %d 重复。\n",id);
            return 0;
        }
    }
    Node *p=malloc(sizeof *p);
    if (!p) { puts("内存不足。"); return 0; }
    p->id=id;
    strcpy(p->name,name);
    strcpy(p->category,category);
    p->total=total;
    p->out=out;
    p->next=NULL;
    tail->next=p;
    return 1;
}

/* 先把头结点接到下一项，再释放旧的第一项。 */
void clearList(Node *head) {
    while (head->next) {
        Node *first=head->next;
        head->next=first->next;
        free(first);
    }
}
/* 只接受十进制数字，上限检查放在下一次乘 10 之前。 */
static int number(const char *s,int max,int *value) {
    int n=0;
    if (!*s) return 0;
    for (; *s; s++) {
        if (*s<'0' || *s>'9') return 0;
        int digit=*s-'0';
        if (n>(max-digit)/10) return 0;
        n=n*10+digit;
    }
    *value=n;
    return 1;
}

/* 用四个分隔符切出五列，保留空字段供校验。 */
static int parseRow(Node *head,char *line) {
    char *field[5]={line};
    for (int i=1; i<5; ++i) {
        char *sep=strchr(field[i-1],'|');
        if (!sep) { puts("字段不足五列。"); return 0; }
        *sep='\0';
        field[i]=sep+1;
    }
    int id,total,out;
    if (strchr(field[4],'|')) { puts("字段超过五列。"); return 0; }
    if (!number(field[0],999999,&id) || !number(field[3],9999,&total)
        || !number(field[4],9999,&out)) {
        puts("编号或数量格式错误。"); return 0;
    }
    return appendItem(head,id,field[1],field[2],total,out);
}

/* 先读取到临时表。任何一行失败都不会改动原表。 */
int load(Node *head,const char *path) {
    FILE *fp=fopen(path,"rb");
    if (!fp) { puts("打开失败，请检查文件路径。"); return 0; }
    Node temp={0};
    char line[512];
    int rows=0,ok=1;
    for (;;) {
        size_t len=0;
        int ch;
        while ((ch=fgetc(fp))!=EOF && ch!='\n') {
            if (ch==0 || len>=sizeof line-1) {
                puts("行过长或含有非法空字符。"); ok=0; break;
            }
            line[len++]=(char)ch;
        }
        if (!ok || (ch==EOF && !len)) break;
        if (len && line[len-1]=='\r') len--;
        line[len]='\0';
        char *start=line;
        if (!rows && !strncmp(line,"\xEF\xBB\xBF",3)) start+=3;
        if (!parseRow(&temp,start)) { ok=0; break; }
        rows++;
    }
    if (ferror(fp)) { puts("文件读取出错。"); ok=0; }
    if (fclose(fp)!=0) ok=0;
    if (!ok) {
        printf("加载失败，已完整读取 %d 行，原数据保留。\n",rows);
        clearList(&temp);
        return 0;
    }
    clearList(head);
    head->next=temp.next;
    printf("已加载 %d 种器材。\n",rows);
    return 1;
}

/* 先独占创建同目录临时文件，写入和关闭成功后再替换目标。 */
int save(const Node *head,const char *path) {
    char temp[540];
    if (!*path || strlen(path)>511) return 0;
    snprintf(temp,sizeof temp,"%s.tmp",path);
    FILE *fp=fopen(temp,"wbx");
    if (!fp) { puts("无法创建临时文件，请检查路径、权限或同名 .tmp 文件。"); return 0; }
    int ok=1;
    for (const Node *p=head->next; p; p=p->next) {
        if (fprintf(fp,"%d|%s|%s|%d|%d\n",p->id,p->name,p->category,p->total,p->out)<0) {
            ok=0; break;
        }
    }
    if (fclose(fp)!=0) ok=0;
#ifdef _WIN32
    if (ok) ok=MoveFileExA(temp,path,MOVEFILE_REPLACE_EXISTING)!=0;
#else
    if (ok) ok=rename(temp,path)==0;
#endif
    if (!ok) { remove(temp); puts("保存失败，请检查路径及写入权限。"); return 0; }
    printf("已保存到 %s\n",path);
    return 1;
}
void stats(const Node *head) {
    long long total=0,out=0;
    int count=0;
    for (const Node *p=head->next; p; p=p->next) {
        total+=p->total;
        out+=p->out;
        count++;
    }
    printf("品种 %d | 总量 %lld | 已借 %lld | 可借 %lld\n",count,total,out,total-out);
}

/* M3：可借数始终从实际库存计算，避免和文件中的两项数量不一致。 */
static int available(const Node *p)
{
    return p->total - p->out;
}

static int lowStock(const Node *p)
{
    return available(p) <= 2;
}

/* 借出和归还共用输入与检查，成功时才通知主菜单需要保存。 */
static int transact(Node *head, int borrowing)
{
    int id, n;
    if (!bPromptPositiveInt("器材编号（# 取消）：", "编号", &id))
        return 0;
    Node *p = bFindById(head, id);
    if (!p) { puts("未找到器材。"); return 0; }
    showItem(p);
    int limit = borrowing ? available(p) : p->out;
    if (!limit) {
        puts(borrowing ? "库存不足，已全部借出。" : "该器材没有借出记录。");
        return 0;
    }
    if (!bReadInt(borrowing ? "借出数量（# 取消）：" : "归还数量（# 取消）：", &n))
        return 0;
    if (n <= 0) { puts("数量必须大于 0。"); return 0; }
    if (n > limit) {
        printf("%s，本次最多 %d 件。\n", borrowing ? "库存不足" : "超过已借数量", limit);
        return 0;
    }
    p->out += borrowing ? n : -n;
    puts(borrowing ? "借出成功。" : "归还成功。");
    showItem(p);
    if (lowStock(p)) puts("低库存提醒：可借数量不超过 2 件。");
    return 1;
}

static void alert(const Node *head)
{
    int count = 0;
    for (const Node *p = head->next; p; p = p->next) {
        if (lowStock(p)) {
            showItem(p);
            ++count;
        }
    }
    printf("低库存（可借不超过 2 件）共 %d 种。\n", count);
}

/* 同库存按编号升序。插入时移动整个结点，保留名称与数量的对应关系。 */
static int comesBefore(const Node *a, const Node *b)
{
    if (available(a) != available(b))
        return available(a) < available(b);
    return a->id < b->id;
}

static int sortItems(Node *head)
{
    Node sorted = {0};
    int changed = 0;
    while (head->next) {
        Node *item = head->next;
        head->next = item->next;
        Node *prev = &sorted;
        while (prev->next && comesBefore(prev->next, item))
            prev = prev->next;
        if (prev->next) changed = 1;
        item->next = prev->next;
        prev->next = item;
    }
    head->next = sorted.next;
    puts("按可借数量升序，同量按编号升序：");
    showAll(head);
    return changed;
}

int main(void)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
    Node head={0};
    int op,dirty=0;
    char path[256];
    for (;;) {
        puts("\n校园体育器材借还系统  M3");
        puts("1 查看全部   2 新增      3 删除       4 修改");
        puts("5 编号查询   6 名称查询  7 加载文件   8 保存文件");
        puts("9 库存汇总  10 借出     11 归还      12 库存排序");
        puts("13 低库存提醒       0 退出    |    首次使用选 7 加载 data/items.txt");
        if (!bReadInt("请选择：",&op)) {
            if (feof(stdin) || ferror(stdin)) break;
            continue;
        }
        if (op==0) {
            if (dirty && !bConfirm("还有未保存的修改，放弃并退出？(y/N)：")) continue;
            dirty=0;
            break;
        }
        switch(op) {
        case 1: showAll(&head); break;
        case 2: dirty |= add(&head); break;
        case 3: dirty |= removeItem(&head); break;
        case 4: dirty |= edit(&head); break;
        case 5: find(&head); break;
        case 6: search(&head); break;
        case 7: case 8:
            if (op==7 && dirty && !bConfirm("加载会替换未保存的数据，继续？(y/N)：")) break;
            if (!bPromptText(op==7?"加载路径（如 data/items.txt）：":"保存路径（如 result.txt）：",
                             "路径",path,sizeof path,0)) break;
            if (op==7 ? load(&head,path) : save(&head,path)) {
                dirty=0;
                puts("操作成功。");
            } else puts("操作未完成。");
            break;
        case 9: stats(&head); break;
        case 10: dirty |= transact(&head, 1); break;
        case 11: dirty |= transact(&head, 0); break;
        case 12: dirty |= sortItems(&head); break;
        case 13: alert(&head); break;
        default: puts("请输入 0 到 13 之间的整数。");
        }
    }
    if (dirty) puts("输入结束，仍有未保存的修改。");
    clearList(&head);
    puts("已退出。");
    return 0;
}
