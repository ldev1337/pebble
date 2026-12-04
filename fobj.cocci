@@
struct fobj *f;
@@
(
- f->vn
+ f->u.file.vn
|
- f->term
+ f->u.term
|
- f->pipe
+ f->u.pipe
|
- f->buf
+ f->u.mem.buf
|
- f->size
+ f->u.mem.size
|
- f->cap
+ f->u.mem.cap
|
- f->commit
+ f->u.mem.commit
)

@@
struct fobj f;
@@
(
- f.vn
+ f.u.file.vn
|
- f.term
+ f.u.term
|
- f.pipe
+ f.u.pipe
|
- f.buf
+ f.u.mem.buf
|
- f.size
+ f.u.mem.size
|
- f.cap
+ f.u.mem.cap
|
- f.commit
+ f.u.mem.commit
)
