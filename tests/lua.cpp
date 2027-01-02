#include <clocale>
#include <cstdlib>
#include <flint/lua_app.h>
#include <iostream>
#include <new>
#include <string>
static bool failNativeAllocation = false;
void *operator new(std::size_t size, const std::nothrow_t &) noexcept {
    if (failNativeAllocation)
        return nullptr;
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}
using namespace flint;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            std::cerr << __LINE__ << ": " #x "\n";                                                 \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (false)
int main() {
    FlintRender::Scene scene;
    FlintRender::Op background;
    background.kind = FlintRender::Rect;
    background.w = 280;
    background.h = 240;
    scene.add(background);
    scene.add(background);
    LuaApp app;
    constexpr auto memory = 32 * 1024;
    auto load = [&](std::string_view source, uint32_t instructions = 4096) {
        return app.load(source, memory, instructions, scene);
    };
    failNativeAllocation = true;
    CHECK(load("return {}") == Error::resource_exhausted);
    CHECK(!app.active() && app.used() == 0);
    failNativeAllocation = false;
    CHECK(LuaApp::nativeBytes() >= sizeof(LuaValue) * 16);
    CHECK(load("local n=0; return {update=function(dt,pressed) n=n+1; "
               "ignite.value('score',n); ignite.set(2,'x',n) end}") == Error::ok);
    CHECK(app.active() && app.used() > 0 && app.peak() <= memory);
    CHECK(app.update(33, true) == Error::ok);
    CHECK(scene.ops[1].x == 2 && app.values()[0].value == 2);
    CHECK(app.update(1001, false) == Error::invalid_argument);
    app.stop();
    CHECK(!app.active() && app.used() == 0);
    CHECK(load("while true do end") == Error::execution_limit);
    CHECK(!app.active());
    CHECK(load("return {update=function() while true do end end}") == Error::execution_limit);
    CHECK(load("local t={}; local i=1; while true do t[i]=i; i=i+1 end", 100000) ==
        Error::resource_exhausted);
    CHECK(load("return {update=function() local t={}; local i=1; while true do "
               "t[i]=i; i=i+1 end end}",
              100000) == Error::resource_exhausted);
    for (const auto *source : {
             "os.execute('id')",
             "io.open('x')",
             "require('x')",
             "debug.sethook()",
             "load('while true do end')",
             "dofile('x')",
             "pcall(function() end)",
             "coroutine.create(function() end)",
             "setmetatable({},{})",
             "return {}",
             "return {update=function() ignite.set(1,'x',12) end}",
             "return {update=function() ignite.set(2,'x',99999) end}",
             "return {update=function() ignite.value('bad.key',1) end}",
             "return {update=function() ignite.value('a',2147483648) end}",
             "return {update=function() for i=1,100 do ignite.value('x'..i,i) "
             "end end}",
             "return {update=function() ignite.set(2,'x',0/0) end}",
         }) {
        CHECK(load(source) != Error::ok);
        CHECK(!app.active());
    }
    CHECK(load("return {update=function() ignite.set(2,'x',5); ignite.value('fixed',7) end}") ==
        Error::ok);
    CHECK(app.visualChanged());
    CHECK(app.update(33, false) == Error::ok && !app.visualChanged());
    CHECK(load("local n=0; return {update=function() n=n+1; ignite.value('fixed',n) end}") ==
        Error::ok);
    CHECK(app.update(33, false) == Error::ok && app.visualChanged());
    CHECK(load("\x1bLua") == Error::invalid_argument);
    CHECK(load("not valid lua") != Error::ok);
    CHECK(load(std::string("return ") + std::string(300, '(') + "1" + std::string(300, ')')) !=
        Error::ok);
    for (int i = 0; i < 100; ++i) {
        CHECK(load("return {update=function() ignite.value('ok',7) end}") == Error::ok);
        CHECK(app.values()[0].value == 7);
        app.stop();
        CHECK(app.used() == 0);
    }
    CHECK(load("local n=0; return {update=function() n=n+1; if n>1 then while "
               "true do end end end}") == Error::ok);
    CHECK(app.update(33, false) == Error::execution_limit);
    CHECK(!app.active());
    AppHost host;
    host.enabled = true;
    constexpr auto absent = "if ignite.utf8_next or string or utf8 then return false end return "
                            "{update=function() end}";
    CHECK(app.load(absent, memory, 4096, scene, host) == Error::ok);
    AppHost cursor = host;
    cursor.utf8Cursor = true;
    CHECK(app.loadService(absent, memory, 4096, cursor) == Error::ok);
    cursor.enabled = false;
    CHECK(app.load(absent, memory, 4096, scene, cursor) == Error::ok);
    cursor.enabled = true;
    auto read = [&](const std::string &args) {
        return app.load("ignite.utf8_next(" + args + "); return {update=function() end}", memory,
            4096, scene, cursor);
    };
    CHECK(read("'" + std::string(MaxAppString, 'a') + "',192") == Error::ok);
    CHECK(read("'" + std::string(MaxAppString + 1, 'a') + "',1") == Error::invalid_argument);
    for (const auto *args : {"", "1,1", "'a'", "'a',1,2", "'a','1'", "'a',1.0", "'a',0", "'a',-1",
             "'a',3", "'\\xc2\\x80',2", "'\\x80',1", "'\\xc0\\x80',1", "'\\xe0\\x80\\x80',1",
             "'\\xf0\\x80\\x80\\x80',1", "'\\xed\\xa0\\x80',1", "'\\xf4\\x90\\x80\\x80',1",
             "'\\xf5\\x80\\x80\\x80',1", "'\\xf0\\x90\\x80',1", "'\\xe0\\xa0x',1"})
        CHECK(read(args) == Error::invalid_argument);
    constexpr auto boundaries = R"(
        local next = ignite.utf8_next
        local s = '\0\xC2\x80\xE0\xA0\x80\xF4\x8F\xBF\xBF'
        local p = 1
        for i=1,4 do
            local ch,n = next(s,p)
            if #ch ~= i or n ~= p+i then return false end
            p = n
        end
        if string or utf8 or next('',1) ~= nil or next(s,p) ~= nil or
           next('a\x80',1) ~= 'a' or next('\x80b',2) ~= 'b' then return false end
        return {update=function() end}
    )";
    CHECK(app.load(boundaries, memory, 4096, scene, cursor) == Error::ok);
    // Repeat using the host character locale when available.
    if (std::setlocale(LC_CTYPE, "")) {
        CHECK(app.load(boundaries, memory, 4096, scene, cursor) == Error::ok);
        std::setlocale(LC_CTYPE, "C");
    }
    for (auto kind : {FlintRender::CatalogIcon, FlintRender::ResourceImage}) {
        scene.ops[1].kind = kind;
        scene.ops[1].w = scene.ops[1].h = 48;
        CHECK(app.load("ignite.set(2,'x',5); return {update=function() end}", memory, 4096, scene,
                  host) == Error::ok);
        CHECK(scene.ops[1].x == 5);
        CHECK(app.load("ignite.set(2,'w',64); return {update=function() end}", memory, 4096, scene,
                  host) == Error::invalid_argument);
        CHECK(scene.ops[1].w == 48);
    }
    std::cout << "Lua limits, forbidden APIs, invalid code and repeated "
                 "teardown: passed\n";
}
