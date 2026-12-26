#include <stdio.h>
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

void showAll(const Node *head)
{
    const Node *p = head->next;  // 跳过头结点
    if (p == NULL) {
        printf("暂无器材信息。\n");
        return;
    }

    while (p != NULL) {
        printf("%d %s %s 总数%d 已借%d 可借%d\n",
               p->id, p->name, p->category,
               p->total, p->out, p->total - p->out);
        p = p->next;
    }
}

int main(void)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    Node head = {0};  // 头结点不存放器材，初始时 next 为空
    char input[64], choice, extra;

    while (1) {
        printf("\n校园体育器材借还系统\n");
        printf("1. 查看全部器材\n");
        printf("0. 退出系统\n");
        printf("请选择：");
        fflush(stdout);

        if (fgets(input, sizeof input, stdin) == NULL)
            break;
        if (sscanf(input, " %c %c", &choice, &extra) != 1) {
            printf("请输入 0 或 1。\n");
            continue;
        }

        if (choice == '0')
            break;
        else if (choice == '1')
            showAll(&head);
        else
            printf("请输入 0 或 1。\n");
    }

    printf("已退出系统。\n");
    return 0;
}
