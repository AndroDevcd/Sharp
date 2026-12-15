# std.ipc: talking between programs on one machine

You write an interface, mark it `@ipc`, and the compiler writes the classes that carry the calls.

```sharp
import ( std.io, std.json, std.ipc )

@json
class picture {
    path : string = "";
    width : _int64 = 0;
}

@ipc
interface thumbnailer {
    def make(path: string, width: _int64) : picture;     // ask and wait
    @oneway def forget(path: string);                    // send and carry on
    def progress(path: string) : ipc_flow<_int64>;       // many answers
}

@ipc_service
class thumbnails : thumbnailer {
    override def make(path: string, width: _int64) : picture {
        made := new picture();
        made.path = path;
        made.width = width;
        return made;
    }
    override def forget(path: string) { }
    override def progress(path: string) : ipc_flow<_int64> {
        return new ipc_flow<_int64>({ out ->
            for(i : _int64 = 1; i <= 100; i++) {
                if(!out.emit(i)) { return; }             // false: the caller wants no more
            }
        });
    }
}
```

`@ipc_service` is required on the class that does the work, and it must implement exactly one interface.

## The three classes

| Written class | What it is for |
| --- | --- |
| `thumbnailer_service_host` | serves calls in this program |
| `thumbnailer_service_client` | calls a host in another program |
| `thumbnailer_service_pool<thumbnails>` | starts worker processes and calls them |

An interface whose name already ends in `_service` does not get the word twice.

### Two programs

```sharp
// the service
host := new thumbnailer_service_host(new thumbnails());
host.on_connect({ who -> println("program " + who.process_id + " connected"); });
host.on_disconnect({ who -> println("it left"); });
host.serve();                       // or start() ... stop()

// any other program of the same user
service := new thumbnailer_service_client();
service.timeout(5000);
service.on_disconnect({ -> println("the service went away"); });
made := service.make("cat.png", 200);
service.progress("cat.png").collect_while({ percent -> return percent < 50; });
```

### Worker processes of one program

```sharp
pool := new thumbnailer_service_pool<thumbnails>(4);     // 0: one per processor
made := pool.make("cat.png", 200);                       // goes to a free worker
pool.close();                                            // also done when the program ends
```

A worker is this program started again. It runs the program's static setup and then only the
service: never `main`. A worker that dies is replaced; the call it was working on fails with
`ipc_unreachable` and is not sent again. Workers end when their parent does, also when the parent
is killed.

The service class needs a constructor with no arguments, since each worker makes its own.

## Names

A host and a client find each other by a name: the interface's name, or `@ipc("name")`, or
`named("...")` at run time. Letters, digits, `_`, `-` and `.`. One program at a time serves a name.

## What can be sent

Text, `_int64` and the smaller numbers, `decimal`, `bool`, enums, classes with `@json`, and lists
of those. Any of them may be `?` (but not the items of a list, and a list holds no lists). A function may give nothing, and `ipc_flow<t>` gives many.
Anything else is a compile error. One message is at most 16 MB.

## Errors

All are `ipc_exception`.

| Exception | When |
| --- | --- |
| `ipc_unreachable` | nobody serves the name, or the connection was lost |
| `ipc_timeout` | no answer in time (30 seconds unless `timeout(ms)` says other) |
| `ipc_remote_error` | the service threw; `kind` is the class of what it threw |
| `ipc_no_such_method` | the service is an older program without that function |

A call is never sent a second time by itself, because it may already have run.

## Order and threads

What one thread sends arrives in that order, `@oneway` included. Calls from different threads and
programs run at the same time, so guard what the service shares (`lock`, an atomic).

## In the service

`ipc_caller.current()` is the program being answered: `process_id`, and `is_cancelled()` once it has
stopped waiting. The work is not undone for you.

## How it works

Unix domain sockets on Linux and Windows (10 and later). The socket files are in
`%USERPROFILE%\.sharp\ipc`, `$XDG_RUNTIME_DIR/sharp-ipc` or `/tmp/sharp-ipc-<user>`, which only
the same user can open. Nothing is reachable from another machine.

## Not built

Letting other users connect, starting a service when it is first called, and a tool that lists and
calls services.
