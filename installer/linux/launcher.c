/* The zip application follows the ELF image. Use the system interpreter
   in isolated mode so neither cwd nor PYTHONPATH can replace its modules. */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    char file[4096];
    ssize_t n = readlink("/proc/self/exe", file, sizeof(file));
    if (n < 1 || (size_t)n >= sizeof(file)) return 2;
    file[n] = 0;
    char **args = calloc(argc + 3, sizeof(*args));
    if (!args) return 2;
    args[0] = "/usr/bin/python3";
    args[1] = "-I";
    args[2] = file;
    for (int i = 1; i < argc; ++i) args[i+2] = argv[i];
    execv(args[0], args);
    perror(args[0]);
    return 2;
}
