# Drives the Lua debugger as an editor would, no game files needed: python tests/daptest.py [build folder]
import json, os, socket, subprocess, sys, tempfile, time

OWN = """require( "ui.stock" ) hidden = __caught == nil and __trace == nil
local unit = 3
total = 0
local function add( a, b )
	local sum = a + b
	local names = { "one", "two", key = "three", [10] = false }
	return sum
end
local function each( count )
	for i = 1, 2 do
		total = total + add( i, unit )
	end
	stock_twice( count )
	return total
end
box = ConstructLUIElement()
box.id = "box"
box.numbers = { 5, 6 }
__element.setAlpha( box, 0.5 )
local child = ConstructLUIElement()
__element.addElementToC( box, child )
local model = Engine.CreateModel( Engine.GetModelForController( 0 ), "test.count" )
Engine.SetModelValue( model, 1 )
__element.subscribeToModel( box, model, function ( m )
	local count = Engine.GetModelValue( m )
	each( count )
	if count % 20 == 0 then
		local gone = nil
		gone.x = count
	end
	last = count
end )
__element.subscribeToModel( box, model, function ( m )
	second = Engine.GetModelValue( m )
end )
"""
STOCK = """-- moved
function stock_twice( n )
	local double = n * 2
	return double
end
"""
good = bad = 0


def check(name, have, want=True):
    global good, bad
    ok = want(have) if callable(want) else have == want
    good, bad = good + ok, bad + (not ok)
    print("%s %s%s" % ("ok    " if ok else "FAILED", name, "" if ok else ": %r" % (have,)), flush=True)


class Dap:
    def __init__(self, port):
        end = time.time() + 5
        while True:
            try:
                self.s = socket.create_connection(("127.0.0.1", port), 2)
                break
            except OSError:
                if time.time() > end:
                    raise
                time.sleep(0.1)
        self.buf, self.seq, self.events = b"", 0, []

    def read(self, wait):
        end = time.time() + wait
        while True:
            if b"\r\n\r\n" in self.buf:
                head, rest = self.buf.split(b"\r\n\r\n", 1)
                size = int(head.split(b":")[1])
                if len(rest) >= size:
                    self.buf = rest[size:]
                    return json.loads(rest[:size])
            left = end - time.time()
            if left <= 0:
                return None
            self.s.settimeout(left)
            try:
                data = self.s.recv(65536)
            except socket.timeout:
                return None
            if not data:
                raise EOFError
            self.buf += data

    def ask(self, command, **args):
        self.seq += 1
        body = json.dumps({"seq": self.seq, "type": "request", "command": command, "arguments": args}).encode()
        self.s.sendall(b"Content-Length: %d\r\n\r\n" % len(body) + body)
        while True:
            m = self.read(5)
            if m is None:
                raise TimeoutError(command)
            if m["type"] == "response" and m["request_seq"] == self.seq:
                return m
            self.events.append(m)

    def event(self, name, wait=5):
        end = time.time() + wait
        while True:
            for i, m in enumerate(self.events):
                if m["event"] == name:
                    return self.events.pop(i)["body"]
            m = self.read(max(0, end - time.time()))
            if m is None:
                return None
            self.events.append(m)

    def breaks(self, *lines, **source):
        return self.ask("setBreakpoints", source=source or {"path": SCRIPT}, breakpoints=[l if isinstance(l, dict) else {"line": l} for l in lines])["body"]["breakpoints"]

    def where(self, wait=5):
        e = self.event("stopped", wait)
        if not e:
            return None, None, None
        self.frames = self.ask("stackTrace", threadId=e["threadId"])["body"]["stackFrames"]
        return e["reason"], self.frames[0]["line"], [f["name"] for f in self.frames]

    def vars(self, ref):
        return {v["name"]: v for v in self.ask("variables", variablesReference=ref)["body"]["variables"]}

    def scope(self, name, frame=1):
        return next(s["variablesReference"] for s in self.ask("scopes", frameId=frame)["body"]["scopes"] if s["name"] == name)

    def value(self, text, frame=1):
        m = self.ask("evaluate", expression=text, frameId=frame)
        return m["body"].get("result") if m["success"] else "! " + m["message"]

    def go(self, command="continue"):
        self.ask(command, threadId=1)

    def start(self, *lines):
        check("initialize", self.ask("initialize")["success"])
        self.ask("attach")
        self.breaks(*lines)
        self.ask("setExceptionBreakpoints", filters=["own"])
        self.ask("configurationDone")


def line(text, script=OWN):
    return next(i + 1 for i, l in enumerate(script.split("\n")) if text in l)


here = tempfile.mkdtemp()
for folder, name, text in (("own", "test.lua", OWN), ("stock", "stock.lua", STOCK)):
    os.makedirs(os.path.join(here, folder, "ui"))
    open(os.path.join(here, folder, "ui", name), "w", newline="\n").write(text)
SCRIPT, PORT = os.path.join(here, "own", "ui", "test.lua"), 28977
build = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build")
out = open(os.path.join(here, "out.txt"), "w")
run = subprocess.Popen([os.path.join(build, "debugtest.exe"), str(PORT), os.path.join(here, "own"), os.path.join(here, "stock"), "50"], stdout=out, stderr=out)
try:
    EACH, SUM, CALL, TWICE = line("each( count )", OWN[OWN.index("local count"):]) + OWN[:OWN.index("local count")].count("\n"), line("local sum"), line("total + add"), line("\tstock_twice")
    d = Dap(PORT)
    d.start(EACH)
    check("breakpoint told as placed", (d.event("breakpoint") or {}).get("breakpoint", {}).get("verified"))
    check("breakpoint", d.where()[:2], ("breakpoint", EACH))
    check("local", d.value("count"), "1")
    d.go("stepIn")
    check("step into", d.where()[1:], lambda x: x[0] == line("for i = 1") and x[1][0] == "each" and len(x[1]) == 3)
    d.go("next")
    check("step over", d.where()[1], CALL)
    d.go("stepIn")
    r = d.where()
    check("step into a nested call", (r[1], r[2][:2]), (SUM, ["add", "each"]))
    d.go("next")
    d.where()
    d.go("next")
    check("next line", d.where()[1], SUM + 2)
    v = d.vars(d.scope("Locals"))
    check("locals", [v[k]["value"] for k in ("a", "b", "sum")], ["1", "3", "4"])
    names = d.vars(v["names"]["variablesReference"])
    check("a table", [(k, x["value"]) for k, x in names.items()], [("[1]", '"one"'), ("[2]", '"two"'), ("[10]", "false"), ("key", '"three"')])
    check("a table's path", (names["key"]["evaluateName"], d.value(names["key"]["evaluateName"])), ("names.key", '"three"'))
    check("upvalues of the caller", d.vars(d.scope("Upvalues", 2))["unit"]["value"], "3")
    for text, want in (("a + b * 2", "7"), ("names[1] .. sum", '"one4"'), ("#names", "2"), ("total", "0"), ("nothing", "nil"), ("string.upper(names[2])", '"TWO"'), ("box.numbers[2]", "6"),
                       ("nothing.x", lambda x: "attempt to index global 'nothing'" in x), ("a +", lambda x: x[0] == "!"), ("(function() while true do end end)()", lambda x: "ran too long" in x)):
        check(text, d.value(text), want)
    check("a caller's locals", d.value("count", 3), "1")
    box = d.vars(d.ask("evaluate", expression="box", frameId=1)["body"]["variablesReference"])
    check("an element", (d.value("box"), box["id"]["value"], box["(children)"]["value"]), ('element 1 box', '"box"', "1"))
    check("an element on the screen", d.vars(box["(on screen)"]["variablesReference"])["alpha"]["value"], "0.5")
    models = d.vars(d.scope("Models"))
    check("models", d.vars(models["test"]["variablesReference"])["count"]["value"], "1")
    check("set a local", (d.ask("setVariable", variablesReference=d.scope("Locals"), name="sum", value="a + 99")["success"], d.value("sum")), (True, "100"))
    check("set in a table", (d.ask("setVariable", variablesReference=v["names"]["variablesReference"], name="key", value="'new'")["success"], d.value("names.key")), (True, '"new"'))
    check("set in an element", (d.ask("setVariable", variablesReference=d.ask("evaluate", expression="box", frameId=1)["body"]["variablesReference"], name="id", value="'other'")["success"], d.value("box.id")), (True, '"other"'))
    check("set what is not there", d.ask("setVariable", variablesReference=v["names"]["variablesReference"], name="none", value="1")["success"], False)
    d.value("sum = 7")
    check("a statement in the console", d.value("sum"), "7")
    d.go("stepOut")
    check("step out", d.where()[1:], lambda x: x[0] in (CALL, CALL - 1) and x[1][0] == "each")
    check("the changed value went on", d.value("total"), lambda x: int(x) >= 7)
    d.breaks(TWICE)
    d.go()
    check("breakpoint moved on", d.where()[:2], ("breakpoint", TWICE))
    d.go("stepIn")
    r = d.where()
    source = d.frames[0]["source"]
    check("a repaired stock script", (r[1], "path" in source, d.ask("source", source=source, sourceReference=source["sourceReference"])["body"]["content"].split("\n")[r[1] - 1].strip()), (4, False, "local double = n * 2"))
    check("breakpoint in the repaired text", d.breaks(5, **source)[0]["verified"])
    d.breaks()
    d.go()
    check("it stops there", d.where()[:2], ("breakpoint", 5))
    d.breaks(**source)
    d.breaks({"line": EACH, "condition": "count % 5 == 3"})
    d.go()
    check("condition", (d.where()[1], int(d.value("count")) % 5), (EACH, 3))
    models = d.vars(d.scope("Models"))
    check("set a model", (d.ask("setVariable", variablesReference=models["test"]["variablesReference"], name="count", value="1003")["success"], d.value("second")), (True, "1003"))
    d.breaks({"line": EACH, "hitCondition": "3"})
    before = int(d.value("count"))
    d.go()
    d.where()
    check("hit count", int(d.value("count")) - before, 3)
    d.breaks({"line": EACH, "logMessage": "count {count} of {box.id}"})
    d.go()
    e = d.event("output")
    check("log point", e and e["output"], lambda x: x and x.startswith("count ") and x.endswith(" of other\n"))
    d.breaks()
    r = d.where()
    check("a script error holds where it happened", (r[0], r[1]), ("exception", line("gone.x")))
    check("scripts cannot reach the error handler", d.value("hidden"), "true")
    check("its message", d.ask("exceptionInfo", threadId=1)["body"]["description"], lambda x: "attempt to index local 'gone'" in x)
    check("its locals", int(d.value("count")) % 20, 0)
    d.go()
    e = None
    while e is None or "script error" not in e["output"]:
        e = d.event("output")
    check("the error is printed", "gone" in e["output"])
    d.breaks(line("last = count"))
    d.where()
    d.breaks()
    d.go("next")
    check("step to the end", d.where()[:2], ("step", line("last = count") + 1))
    d.go("next")
    check("a step from the end does not stop in the next callback", d.event("stopped", 0.15), None)
    d.ask("pause", threadId=1)
    check("pause", d.where()[0], "pause")
    time.sleep(1.2)
    check("held longer than a script may run", d.value("1 + 1"), "2")
    d.breaks(EACH)
    d.go()
    check("no time was lost", d.where()[:2], ("breakpoint", EACH))
    d.s.close()
    d = Dap(PORT)
    d.start(EACH)
    check("a second editor", d.where()[:2], ("breakpoint", EACH))
    d.ask("disconnect")
finally:
    run.terminate()
    run.wait()
    out.close()
    print(open(os.path.join(here, "out.txt")).read()[-1500:])
print("%d good, %d bad" % (good, bad))
sys.exit(bad != 0)
