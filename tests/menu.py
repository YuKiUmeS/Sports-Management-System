"""在工程根目录执行 python tests/menu.py，使用独立临时目录。"""
import os, subprocess, tempfile, shutil
from pathlib import Path
root=Path(__file__).resolve().parents[1]
exe=root/('sports.exe' if os.name=='nt' else 'sports')
with tempfile.TemporaryDirectory() as d:
    shutil.copytree(root/'data',Path(d)/'data')
    def check(title,commands,*expected):
        run=subprocess.run([exe],cwd=d,input=commands+'\n0\ny\n',capture_output=True,check=True,encoding='utf8',timeout=5)
        for x in expected:
            if x not in run.stdout: raise ValueError((title,x,run.stdout))
        print('PASS',title,' / '.join(expected))
    start='7\ndata/items.txt\n'
    check('空表','1','暂无器材信息')
    check('按编号查询',start+'5\n101','101 | 篮球')
    check('名称部分匹配',start+'6\n球拍','共找到 2 条记录','103 | 羽毛球拍','104 | 乒乓球拍')
    check('重复编号与取消',start+'2\n101\n#\n9','已存在','品种 5 | 总量 56')
    check('取消删除',start+'3\n105\nn\n5\n105','已取消删除','105 | 跳绳')
    check('禁止删除未还清器材',start+'3\n103','尚有 8 件未归还')
    check('删除中间项',start+'3\n105\ny\n5\n105\n5\n102','未找到编号为 105','102 | 足球')
    check('修改数量并保留名称',start+'4\n103\n\n\n7\n11\ny\n5\n103','不能小于已借出数量','103 | 羽毛球拍 | 球拍 | 总量 11 | 已借 8 | 可借 3')
    check('新增后另存',start+'2\n106\n垫子\n体能\n4\ny\n8\nresult.txt','新增器材成功','已保存到 result.txt')
    check('重启读取','7\nresult.txt\n5\n106\n9','106 | 垫子','品种 6 | 总量 60 | 已借 24 | 可借 36')
    check('删除首项和最后一项','2\n1\nA\nB\n1\ny\n2\n2\nC\nD\n1\ny\n3\n1\ny\n5\n2\n3\n2\ny\n1','2 | C | D','暂无器材信息')
    check('非法输入后恢复','abc\n99\n1','请输入有效的整数','请输入 0 到 9','暂无器材信息')
