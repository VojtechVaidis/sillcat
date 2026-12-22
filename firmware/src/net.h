#pragma once
enum class NetState { Connecting, Portal, Running };
void netBegin(bool recovery);  // recovery: portal starts at once and stays on
void netLoop();
NetState netState();
bool netOnline();              // station connected, true also while the portal runs
const char* netApSsid();       // "Displej-A1B2"
