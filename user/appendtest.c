#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

#define LARGE 8192
#define RECORDS 8

static char record[LARGE];
static char contents[2 * RECORDS * LARGE];
static char *path = "appendtest.log";

static void
writer(int id, int size, int ready, int go, int append)
{
  char signal;
  int fd = open(path, O_WRONLY | (append ? O_APPEND : 0));
  if (write(ready, "r", 1) != 1 || read(go, &signal, 1) != 1 || fd < 0)
    exit(1);
  for (int i = 0; i < RECORDS; i++) {
    memset(record, (id ? 'a' : 'A') + i, size);
    if (write(fd, record, size) != size)
      exit(1);
  }
  close(fd);
  exit(0);
}

// Every record has its own byte value. Check the length, boundaries and
// order for each writer while allowing either writer to go first.
static int
verify(int size, int ordinary)
{
  int count[2] = {0, 0};
  int expected = RECORDS * (LARGE + size);
  int fd = open(path, O_RDONLY);
  struct stat st;
  if (fd < 0)
    return -1;
  int valid = fstat(fd, &st) == 0 && st.size == expected &&
              read(fd, contents, expected) == expected;
  close(fd);
  if (!valid)
    return -1;
  for (int pos = 0; pos < expected;) {
    char byte = contents[pos];
    int id = byte >= 'a';
    int length = id ? size : LARGE;
    if (ordinary && (pos < RECORDS * size) != id)
      return -1;
    if (count[id] >= RECORDS || byte != (id ? 'a' : 'A') + count[id] ||
        length > expected - pos)
      return -1;
    for (int j = 0; j < length; j++)
      if (contents[pos + j] != byte)
        return -1;
    count[id]++;
    pos += length;
  }
  return count[0] == RECORDS && count[1] == RECORDS ? 0 : -1;
}

static int
run(int size, int ordinary)
{
  int ready[2], go[2];
  int fd = open(path, O_CREATE | O_TRUNC | O_WRONLY);
  if (fd < 0)
    return -1;
  // Reserve a prefix for the ordinary writer so its intended overwrites
  // can be distinguished from damage to the appended records.
  int valid = !ordinary || write(fd, record, RECORDS * size) == RECORDS * size;
  close(fd);
  if (!valid || pipe(ready) < 0)
    return -1;
  if (pipe(go) < 0) {
    close(ready[0]);
    close(ready[1]);
    return -1;
  }
  int children = 0;
  for (int id = 0; id < 2; id++) {
    int pid = fork();
    if (pid < 0)
      break;
    if (pid == 0) {
      close(ready[0]);
      close(go[1]);
      writer(id, id ? size : LARGE, ready[1], go[0], !id || !ordinary);
    }
    children++;
  }
  close(ready[1]);
  close(go[0]);
  char signal;
  valid = children == 2;
  for (int i = 0; i < children; i++)
    if (read(ready[0], &signal, 1) != 1)
      valid = 0;
  close(ready[0]);
  if (write(go[1], "gg", children) != children)
    valid = 0;
  close(go[1]);
  for (int i = 0; i < children; i++) {
    int status;
    if (wait(&status) < 0 || status != 0)
      valid = 0;
  }
  return valid ? verify(size, ordinary) : -1;
}

int
main(void)
{
  const char *names[] = {"large + large", "large + small", "large + ordinary"};
  int sizes[] = {LARGE, 16, 16};
  int failed = 0;
  // Refuse to overwrite an existing user file if this test is run manually.
  struct stat st;
  if (stat(path, &st) == 0) {
    fprintf(2, "appendtest: %s already exists\n", path);
    exit(1);
  }
  for (int i = 0; i < 3; i++) {
    int result = run(sizes[i], i == 2);
    printf("%s: %s\n", names[i], result == 0 ? "PASS" : "FAIL");
    failed |= result != 0;
  }
  unlink(path);
  exit(failed);
}
