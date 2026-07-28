# Examples

## kmrpctl

Built when `KEELSON_BUILD_TOOLS=ON` (default). Binary: `build/kmrpctl`.

```
usage: kmrpctl <command> <package.kmrp> [out]
commands:
  info      print package summary
  validate  run structural validation
  export    write worklog table to stdout or file
  dump      write text summary
```

`out` defaults to `-` (stdout). For binary export, pass a file path.

### info

Opens the package with hot-pin enabled and prints library version, record counts, session epoch, slab generation, and basic stats:

```bash
./build/kmrpctl info samples/flightline.kmrp
```

Example fields: `strings`, `worklogs`, `faults`, `parts`, `xrefs`, `sensors`, `epoch`, `slabgen`, `bytes`, `grows`.

### validate

Runs `kmrp_validate`. Prints `ok` on success; otherwise a status string and non-zero exit.

```bash
./build/kmrpctl validate samples/flightline.kmrp
```

### export

Warms the record cache and writes the worklog table via `kmrp_export_worklog_table`:

```bash
./build/kmrpctl export samples/flightline.kmrp worklogs.bin
./build/kmrpctl export samples/flightline.kmrp - > worklogs.bin
```

### dump

Same warm path, then `kmrp_export_summary` (human-readable summary bytes):

```bash
./build/kmrpctl dump samples/flightline.kmrp -
```

Open failures print `kmrp_status_string` and the last diagnostic message.

---

## examples/inspect_package

Built as `keelson_inspect` when `KEELSON_BUILD_EXAMPLES=ON`.

```bash
./build/keelson_inspect package.kmrp
```

What it does:

1. `kmrp_options_init` + `kmrp_session_create`
2. `kmrp_open_file`
3. Prints worklog count
4. `kmrp_resolve_xrefs` and `kmrp_validate` (status ignored for demo brevity)
5. Cursor over `KMRP_REC_WORKLOG`, printing `id`, `status`, `severity`
6. Destroys the session

Minimal pattern for embedding:

```c
kmrp_options opt;
kmrp_options_init(&opt);
kmrp_session *s = kmrp_session_create(&opt);
if (kmrp_open_file(s, path) != KMRP_OK) { /* handle diag */ }
kmrp_cursor *c = kmrp_cursor_open(s, KMRP_REC_WORKLOG);
kmrp_rec_view view;
while (kmrp_cursor_next(c, &view) == KMRP_OK) {
    const kmrp_worklog *w = (const kmrp_worklog *)view.data;
    /* use w while slab generation is unchanged */
}
kmrp_cursor_close(c);
kmrp_session_destroy(s);
```

See [api.md](api.md) for export buffers, checkpoint, and recovery entry points beyond these examples.
