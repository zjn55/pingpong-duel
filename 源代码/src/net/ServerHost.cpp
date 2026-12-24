// ===========================================================================
// net/ServerHost.cpp —— 游戏内后台启动中继 + cpolar 公网隧道
//
// 所有子进程都用 CreateProcessW + CREATE_NO_WINDOW 启动，输出重定向到
// %TEMP% 下的日志文件，不弹任何终端窗口。cpolar 的公网地址从日志
// 「Tunnel established at tcp://host:port」里解析。
// 注意：路径里可能带中文（项目目录「乒乓对决」/ 文件夹「服务器」），
// 所以文件与进程操作全部走 Windows 宽字符 API。
// ===========================================================================
#include "Angel.h"
#include "ServerHost.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <iostream>

#ifndef MAX_PATH
#define MAX_PATH 260
#endif

static const int SRV_RELAY_PORT = 45679;

static int   gState = 0;			// 0 idle / 1 relay / 2 cpolar / 3 ready / 4 failed
static char  gAddr[64] = "";		// 公网 host:port
static char  gError[256] = "";		// 失败原因
static char  gCfgError[256] = "";	// 配置检查失败原因
static char  gPython[MAX_PATH * 4] = "";
static char  gCpolar[MAX_PATH * 4] = "";
static char  gRelayPy[MAX_PATH * 4] = "";
static char  gRelayOut[MAX_PATH * 4] = "";
static char  gRelayErr[MAX_PATH * 4] = "";
static char  gCpolarOut[MAX_PATH * 4] = "";
static char  gCpolarErr[MAX_PATH * 4] = "";

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <cwchar>

static HANDLE      gRelayProc = NULL;
static HANDLE      gCpolarProc = NULL;
static ULONGLONG   gStartTick = 0;

// UTF-8 → UTF-16
static void u8ToW(const char* s, wchar_t* out, int cap)
{
	if (out == NULL || cap <= 0) return;
	out[0] = L'\0';
	if (s == NULL || *s == '\0') return;
	MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap);
}

// UTF-16 → UTF-8
static void wToU8(const wchar_t* w, char* out, int cap)
{
	if (out == NULL || cap <= 0) return;
	out[0] = '\0';
	if (w == NULL || *w == L'\0') return;
	WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL);
}

// ANSI → UTF-16（环境变量名 / 系统 ANSI 路径）
static void aToW(const char* s, wchar_t* out, int cap)
{
	if (out == NULL || cap <= 0) return;
	out[0] = L'\0';
	if (s == NULL || *s == '\0') return;
	MultiByteToWideChar(CP_ACP, 0, s, -1, out, cap);
}

// 宽字符路径是否存在（且不是目录）
static bool fileExistsW(const wchar_t* path)
{
	if (path == NULL || path[0] == L'\0') return false;
	DWORD a = GetFileAttributesW(path);
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

// UTF-8 路径是否存在（且不是目录）
static bool fileExists(const char* path)
{
	wchar_t w[MAX_PATH * 4];
	u8ToW(path, w, (int)(sizeof(w) / sizeof(w[0])));
	return fileExistsW(w);
}

// 取 exe 所在目录（UTF-8 输出）：路径里含中文也必须正确
static void exeDir(char* out, int cap)
{
	wchar_t path[MAX_PATH * 4];
	DWORD n = GetModuleFileNameW(NULL, path, (DWORD)(sizeof(path) / sizeof(path[0])));
	if (n > 0 && n < (DWORD)(sizeof(path) / sizeof(path[0]))) {
		path[n] = L'\0';
		wchar_t* slash = wcsrchr(path, L'\\');
		if (slash != NULL) {
			*slash = L'\0';
			wToU8(path, out, cap);
			return;
		}
	}
	snprintf(out, (size_t)cap, ".");
}

// 在 PATH 及指定环境变量里找一个可执行文件
// 参数：exeW —— const wchar_t*，如 L"python.exe"；envKey —— const char*，如 "PINGPONG_PYTHON"
static bool findExecutable(const wchar_t* exeW, const char* envKey, char* out, int cap)
{
	wchar_t buf[MAX_PATH * 4];
	DWORD n = SearchPathW(NULL, exeW, NULL, (DWORD)(sizeof(buf) / sizeof(buf[0])), buf, NULL);
	if (n > 0 && n < (DWORD)(sizeof(buf) / sizeof(buf[0]))) {
		wToU8(buf, out, cap);
		return true;
	}
	wchar_t keyW[64];
	aToW(envKey, keyW, 64);
	wchar_t envVal[MAX_PATH * 4];
	DWORD m = GetEnvironmentVariableW(keyW, envVal, (DWORD)(sizeof(envVal) / sizeof(envVal[0])));
	if (m > 0 && m < (DWORD)(sizeof(envVal) / sizeof(envVal[0])) && fileExistsW(envVal)) {
		wToU8(envVal, out, cap);
		return true;
	}
	return false;
}

// 找 Python：PATH → LOCALAPPDATA\Programs\Python\Python* → C:\Python*
static bool findPython(char* out, int cap)
{
	if (findExecutable(L"python.exe", "PINGPONG_PYTHON", out, cap)) return true;

	wchar_t local[MAX_PATH * 4];
	DWORD ln = GetEnvironmentVariableW(L"LOCALAPPDATA", local, (DWORD)(sizeof(local) / sizeof(local[0])));
	if (ln > 0 && ln < (DWORD)(sizeof(local) / sizeof(local[0]))) {
		wchar_t root[MAX_PATH * 4];
		swprintf(root, sizeof(root) / sizeof(root[0]), L"%ls\\Programs\\Python", local);
		wchar_t pat[MAX_PATH * 4];
		swprintf(pat, sizeof(pat) / sizeof(pat[0]), L"%ls\\Python*", root);
		WIN32_FIND_DATAW fd;
		HANDLE h = FindFirstFileW(pat, &fd);
		if (h != INVALID_HANDLE_VALUE) {
			do {
				if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
				wchar_t cand[MAX_PATH * 4];
				swprintf(cand, sizeof(cand) / sizeof(cand[0]), L"%ls\\%ls\\python.exe", root, fd.cFileName);
				if (fileExistsW(cand)) {
					wToU8(cand, out, cap);
					FindClose(h);
					return true;
				}
			} while (FindNextFileW(h, &fd));
			FindClose(h);
		}
	}

	wchar_t pat2[MAX_PATH * 4];
	swprintf(pat2, sizeof(pat2) / sizeof(pat2[0]), L"C:\\Python*");
	WIN32_FIND_DATAW fd2;
	HANDLE h2 = FindFirstFileW(pat2, &fd2);
	if (h2 != INVALID_HANDLE_VALUE) {
		do {
			if ((fd2.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) continue;
			wchar_t cand[MAX_PATH * 4];
			swprintf(cand, sizeof(cand) / sizeof(cand[0]), L"C:\\%ls\\python.exe", fd2.cFileName);
			if (fileExistsW(cand)) {
				wToU8(cand, out, cap);
				FindClose(h2);
				return true;
			}
		} while (FindNextFileW(h2, &fd2));
		FindClose(h2);
	}
	return false;
}

// 找 cpolar：PATH → LOCALAPPDATA / ProgramFiles / ProgramFiles(x86) / USERPROFILE 下的 cpolar\cpolar.exe
static bool findCpolar(char* out, int cap)
{
	if (findExecutable(L"cpolar.exe", "PINGPONG_CPOLAR", out, cap)) return true;
	const wchar_t* vars[4] = { L"LOCALAPPDATA", L"ProgramFiles", L"ProgramFiles(x86)", L"USERPROFILE" };
	for (int i = 0; i < 4; i++) {
		wchar_t base[MAX_PATH * 4];
		DWORD n = GetEnvironmentVariableW(vars[i], base, (DWORD)(sizeof(base) / sizeof(base[0])));
		if (n == 0 || n >= (DWORD)(sizeof(base) / sizeof(base[0]))) continue;
		wchar_t cand[MAX_PATH * 4];
		swprintf(cand, sizeof(cand) / sizeof(cand[0]), L"%ls\\cpolar\\cpolar.exe", base);
		if (fileExistsW(cand)) {
			wToU8(cand, out, cap);
			return true;
		}
	}
	return false;
}

// 找 relay_server.py：打包后 exe 同目录下的 服务器\relay_server.py；开发时在 build\Release 往上找
static bool findRelayScript(char* out, int cap)
{
	char dirU8[MAX_PATH * 4];
	exeDir(dirU8, (int)sizeof(dirU8));
	wchar_t dirW[MAX_PATH * 4];
	u8ToW(dirU8, dirW, (int)(sizeof(dirW) / sizeof(dirW[0])));
	const wchar_t* tails[] = {
		L"\\服务器\\relay_server.py",
		L"\\..\\服务器\\relay_server.py",
		L"\\..\\..\\服务器\\relay_server.py",
		L"\\..\\..\\..\\服务器\\relay_server.py"
	};
	for (int i = 0; i < 4; i++) {
		wchar_t cand[MAX_PATH * 4];
		swprintf(cand, sizeof(cand) / sizeof(cand[0]), L"%ls%ls", dirW, tails[i]);
		if (fileExistsW(cand)) {
			wchar_t full[MAX_PATH * 4];
			DWORD n = GetFullPathNameW(cand, (DWORD)(sizeof(full) / sizeof(full[0])), full, NULL);
			wToU8((n > 0 && n < (DWORD)(sizeof(full) / sizeof(full[0]))) ? full : cand, out, cap);
			return true;
		}
	}
	const wchar_t* rel[] = { L"服务器\\relay_server.py", L"..\\服务器\\relay_server.py" };
	for (int i = 0; i < 2; i++) {
		if (fileExistsW(rel[i])) {
			wchar_t full[MAX_PATH * 4];
			DWORD n = GetFullPathNameW(rel[i], (DWORD)(sizeof(full) / sizeof(full[0])), full, NULL);
			wToU8((n > 0 && n < (DWORD)(sizeof(full) / sizeof(full[0]))) ? full : rel[i], out, cap);
			return true;
		}
	}
	return false;
}

// 检查 cpolar 是否已经登录（%USERPROFILE%\.cpolar\cpolar.yml 里有非空 authtoken）
static bool cpolarAuthtokenOk()
{
	wchar_t up[MAX_PATH * 4];
	DWORD n = GetEnvironmentVariableW(L"USERPROFILE", up, (DWORD)(sizeof(up) / sizeof(up[0])));
	if (n == 0 || n >= (DWORD)(sizeof(up) / sizeof(up[0]))) return false;
	wchar_t path[MAX_PATH * 4];
	swprintf(path, sizeof(path) / sizeof(path[0]), L"%ls\\.cpolar\\cpolar.yml", up);
	FILE* f = _wfopen(path, L"rb");
	if (f == NULL) return false;
	char buf[2048];
	size_t m = fread(buf, 1, sizeof(buf) - 1, f);
	fclose(f);
	buf[m] = '\0';
	const char* p = strstr(buf, "authtoken:");
	if (p == NULL) return false;
	p += strlen("authtoken:");
	while (*p == ' ' || *p == '\t' || *p == '"' || *p == '\'') ++p;
	return !(*p == '\0' || *p == '\r' || *p == '\n' || *p == '"' || *p == '\'');
}

// 后台启动一个进程，输出重定向到日志文件，不显示窗口
// 返回：HANDLE 进程句柄；失败返回 NULL
static HANDLE spawnHidden(const char* cmd, const char* workDir, const char* outPath, const char* errPath)
{
	SECURITY_ATTRIBUTES sa;
	memset(&sa, 0, sizeof(sa));
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;

	wchar_t outW[MAX_PATH * 4], errW[MAX_PATH * 4];
	u8ToW(outPath, outW, (int)(sizeof(outW) / sizeof(outW[0])));
	u8ToW(errPath, errW, (int)(sizeof(errW) / sizeof(errW[0])));
	HANDLE hOut = CreateFileW(outW, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
		&sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	HANDLE hErr = CreateFileW(errW, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
		&sa, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	HANDLE hIn = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
		&sa, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);

	STARTUPINFOW si;
	memset(&si, 0, sizeof(si));
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
	si.wShowWindow = SW_HIDE;
	si.hStdInput = hIn;
	si.hStdOutput = (hOut == INVALID_HANDLE_VALUE) ? NULL : hOut;
	si.hStdError = (hErr == INVALID_HANDLE_VALUE) ? NULL : hErr;

	PROCESS_INFORMATION pi;
	memset(&pi, 0, sizeof(pi));
	wchar_t cmdW[4096];
	u8ToW(cmd, cmdW, (int)(sizeof(cmdW) / sizeof(cmdW[0])));
	wchar_t workW[MAX_PATH * 4];
	wchar_t* workPtr = NULL;
	if (workDir != NULL && workDir[0] != '\0') {
		u8ToW(workDir, workW, (int)(sizeof(workW) / sizeof(workW[0])));
		workPtr = workW;
	}

	BOOL ok = CreateProcessW(NULL, cmdW, NULL, NULL, TRUE, CREATE_NO_WINDOW,
		NULL, workPtr, &si, &pi);
	if (hIn != INVALID_HANDLE_VALUE) CloseHandle(hIn);
	if (hOut != INVALID_HANDLE_VALUE) CloseHandle(hOut);
	if (hErr != INVALID_HANDLE_VALUE) CloseHandle(hErr);
	if (!ok) return NULL;
	if (pi.hThread != NULL) CloseHandle(pi.hThread);
	return pi.hProcess;
}

// 读日志文件末尾内容（最多 cap-1 字节）
// 说明：cpolar 日志很长（debug 逐行刷），地址通常出现在最后几行，
//       所以从文件尾部往回读而不是只读开头 4KB
static size_t readLog(const char* path, char* buf, int cap)
{
	if (buf == NULL || cap < 2) return 0;
	buf[0] = '\0';
	wchar_t pathW[MAX_PATH * 4];
	u8ToW(path, pathW, (int)(sizeof(pathW) / sizeof(pathW[0])));
	FILE* f = _wfopen(pathW, L"rb");
	if (f == NULL) return 0;
	_fseeki64(f, 0, SEEK_END);
	long long sz = _ftelli64(f);
	if (sz < 0) sz = 0;
	long long start = (sz > (long long)(cap - 1)) ? (sz - (cap - 1)) : 0;
	_fseeki64(f, start, SEEK_SET);
	size_t n = fread(buf, 1, (size_t)(cap - 1), f);
	fclose(f);
	buf[n] = '\0';
	return n;
}

// 从 cpolar 日志里解析「Tunnel established at tcp://host:port」
static bool parseCpolarAddr(const char* text, char* out, int cap)
{
	const char* p = strstr(text, "Tunnel established at");
	if (p == NULL) return false;
	const char* t = strstr(p, "tcp://");
	if (t == NULL) return false;
	t += 6;
	const char* s = t;
	const char* e = t;
	while (*e != '\0') {
		char c = *e;
		bool ok = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
			|| c == '.' || c == '-' || c == '_' || c == ':';
		if (!ok) break;
		++e;
	}
	int len = (int)(e - s);
	if (len <= 0 || len >= cap) return false;
	// 如果正好读到缓冲区末尾（后面还是 0），可能是被分块截断的半个地址，等下一块再解析
	if (*e == '\0') return false;
	memcpy(out, s, (size_t)len);
	out[len] = '\0';
	return strchr(out, ':') != NULL;
}

// cpolar 的 debug 日志刷得很快（每秒几十 KB），公网地址那一行可能几秒内就被顶出"末尾 64KB"。
// 所以从 cpolar 启动开始按块顺序扫描日志，保留 500 字节跨块尾巴，避免漏掉 Tunnel established 行。
static unsigned long long gCpolarScanPos = 0;
static char gCpolarCarry[512];
static int  gCpolarCarryLen = 0;

static void resetCpolarScan()
{
	gCpolarScanPos = 0;
	gCpolarCarryLen = 0;
}

static bool scanCpolarLog(const char* path, char* out, int cap)
{
	wchar_t pathW[MAX_PATH * 4];
	u8ToW(path, pathW, (int)(sizeof(pathW) / sizeof(pathW[0])));
	FILE* f = _wfopen(pathW, L"rb");
	if (f == NULL) return false;
	_fseeki64(f, (long long)gCpolarScanPos, SEEK_SET);
	static char chunk[65536];
	static char tmp[65536 + 512 + 1];
	size_t n;
	while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) {
		gCpolarScanPos += (unsigned long long)n;
		int total = gCpolarCarryLen + (int)n;
		memcpy(tmp, gCpolarCarry, (size_t)gCpolarCarryLen);
		memcpy(tmp + gCpolarCarryLen, chunk, n);
		tmp[total] = '\0';
		if (parseCpolarAddr(tmp, out, cap)) {
			fclose(f);
			return true;
		}
		int keep = (total > 500) ? 500 : total;
		memmove(gCpolarCarry, tmp + (total - keep), (size_t)keep);
		gCpolarCarryLen = keep;
	}
	fclose(f);
	return false;
}

// 只清进程，不改状态
static void stopProcs()
{
	if (gRelayProc != NULL) {
		if (WaitForSingleObject(gRelayProc, 0) != WAIT_OBJECT_0) TerminateProcess(gRelayProc, 0);
		WaitForSingleObject(gRelayProc, 300);
		CloseHandle(gRelayProc);
		gRelayProc = NULL;
	}
	if (gCpolarProc != NULL) {
		if (WaitForSingleObject(gCpolarProc, 0) != WAIT_OBJECT_0) TerminateProcess(gCpolarProc, 0);
		WaitForSingleObject(gCpolarProc, 300);
		CloseHandle(gCpolarProc);
		gCpolarProc = NULL;
	}
}

// 启动失败：记下原因、关掉已经起的进程
static void failStart(const char* msg)
{
	stopProcs();
	gState = 4;
	snprintf(gError, sizeof(gError), "%s", (msg != NULL) ? msg : "启动失败");
	std::cout << "[远程联机] 启动失败：" << gError << std::endl;
}

bool serverHostConfigured()
{
	gCfgError[0] = '\0';
	if (!findPython(gPython, (int)sizeof(gPython))) {
		snprintf(gCfgError, sizeof(gCfgError), "未找到 Python 3");
		return false;
	}
	if (!findRelayScript(gRelayPy, (int)sizeof(gRelayPy))) {
		snprintf(gCfgError, sizeof(gCfgError), "未找到 服务器/relay_server.py");
		return false;
	}
	if (!findCpolar(gCpolar, (int)sizeof(gCpolar))) {
		snprintf(gCfgError, sizeof(gCfgError), "未找到 cpolar");
		return false;
	}
	if (!cpolarAuthtokenOk()) {
		snprintf(gCfgError, sizeof(gCfgError), "cpolar 未配置 authtoken");
		return false;
	}
	return true;
}

const char* serverHostConfigError() { return gCfgError; }

void serverHostBegin()
{
	if (gState == 1 || gState == 2 || gState == 3) return;	// 已经在启动 / 已就绪
	stopProcs();
	gAddr[0] = '\0';
	gError[0] = '\0';
	if (!serverHostConfigured()) {
		gState = 4;
		snprintf(gError, sizeof(gError), "%s", gCfgError);
		std::cout << "[远程联机] 无法创建房间：" << gError << std::endl;
		return;
	}

	wchar_t tempW[MAX_PATH * 4];
	DWORD tn = GetTempPathW((DWORD)(sizeof(tempW) / sizeof(tempW[0])), tempW);
	if (tn == 0 || tn >= (DWORD)(sizeof(tempW) / sizeof(tempW[0]))) wcscpy(tempW, L".");
	char tempU8[MAX_PATH * 4];
	wToU8(tempW, tempU8, (int)sizeof(tempU8));
	snprintf(gRelayOut, sizeof(gRelayOut), "%spp_ingame_relay_out.log", tempU8);
	snprintf(gRelayErr, sizeof(gRelayErr), "%spp_ingame_relay_err.log", tempU8);
	snprintf(gCpolarOut, sizeof(gCpolarOut), "%spp_ingame_cpolar_out.log", tempU8);
	snprintf(gCpolarErr, sizeof(gCpolarErr), "%spp_ingame_cpolar_err.log", tempU8);

	char relayDir[MAX_PATH * 4];
	snprintf(relayDir, sizeof(relayDir), "%s", gRelayPy);
	char* slash = strrchr(relayDir, '\\');
	if (slash != NULL) *slash = '\0'; else snprintf(relayDir, sizeof(relayDir), ".");

	char cmd[4096];
	snprintf(cmd, sizeof(cmd), "\"%s\" -u \"%s\" %d", gPython, gRelayPy, SRV_RELAY_PORT);
	gRelayProc = spawnHidden(cmd, relayDir, gRelayOut, gRelayErr);
	resetCpolarScan();
	if (gRelayProc == NULL) {
		failStart("中继服务器启动失败");
		return;
	}
	gStartTick = GetTickCount64();
	gState = 1;
	std::cout << "[远程联机] 正在后台启动中继服务器（TCP " << SRV_RELAY_PORT << "）…" << std::endl;
}

void serverHostPump()
{
	if (gState == 1) {
		if (gRelayProc != NULL && WaitForSingleObject(gRelayProc, 0) == WAIT_OBJECT_0) {
			failStart("中继服务器启动失败（端口 45679 可能被占用）");
			return;
		}
		// 给 Python 一点时间把 45679 端口监听起来，再开隧道
		if (GetTickCount64() - gStartTick >= 1000) {
			char cmd[4096];
			snprintf(cmd, sizeof(cmd), "\"%s\" tcp %d -log=stdout", gCpolar, SRV_RELAY_PORT);
			gCpolarProc = spawnHidden(cmd, NULL, gCpolarOut, gCpolarErr);
			if (gCpolarProc == NULL) {
				failStart("cpolar 启动失败");
				return;
			}
			gStartTick = GetTickCount64();
			gState = 2;
			std::cout << "[远程联机] 正在等待 cpolar 分配公网地址…" << std::endl;
		}
		return;
	}
	if (gState == 2) {
		static char buf[65536];
		char a[64];
		bool gotAddr = scanCpolarLog(gCpolarOut, a, (int)sizeof(a));
		if (!gotAddr && readLog(gCpolarErr, buf, (int)sizeof(buf))) {
			gotAddr = parseCpolarAddr(buf, a, (int)sizeof(a));
		}
		if (gotAddr) {
			snprintf(gAddr, sizeof(gAddr), "%s", a);
			gState = 3;
			std::cout << "[远程联机] 公网地址已就绪：" << gAddr << std::endl;
			return;
		}
		if (gCpolarProc != NULL && WaitForSingleObject(gCpolarProc, 0) == WAIT_OBJECT_0) {
			failStart("cpolar 隧道启动失败（检查登录与隧道数量）");
			return;
		}
		if (GetTickCount64() - gStartTick > 45000) {
			failStart("获取公网地址超时（检查 cpolar 登录）");
		}
	}
}

int serverHostState() { return gState; }
const char* serverHostAddr() { return (gState == 3) ? gAddr : ""; }
const char* serverHostError() { return gError; }

void serverHostShutdown()
{
	stopProcs();
	gState = 0;
	gAddr[0] = '\0';
	gError[0] = '\0';
	gStartTick = 0;
}

#else	// 非 Windows：只保留接口，无实际功能

bool serverHostConfigured() { snprintf(gCfgError, sizeof(gCfgError), "只支持 Windows"); return false; }
const char* serverHostConfigError() { return gCfgError; }
void serverHostBegin() {}
void serverHostPump() {}
int serverHostState() { return 0; }
const char* serverHostAddr() { return ""; }
const char* serverHostError() { return ""; }
void serverHostShutdown() {}

#endif