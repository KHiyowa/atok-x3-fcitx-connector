/* Synthetic worker peer for the GTK lifecycle fixture, never a product test.
 * Exercise the shim's public IIIMCF API and real framing, not a private seam. */
#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

static void *mock_context, *mock_handle;
static pid_t mock_pid;
static int mock_reject_close, mock_wrong_close, mock_create_only;
static int mock_wrong_token, mock_with_string, mock_expect_sets;
static int mock_error;
static char mock_directory[80], mock_socket[108];
static int (*mock_forward)(void *, void *);
static int (*mock_create_set)(const uint16_t *, uint32_t, int,
                             const uint32_t *, int, const uint16_t **, void **);
static int (*mock_ignore)(void *);

static int mock_all(int fd, void *buffer, size_t length, int writing)
{
    unsigned char *p = buffer;
    while (length) {
        ssize_t n = writing ? write(fd, p, length) : read(fd, p, length);
        if (n <= 0) return -1;
        p += n;
        length -= n;
    }
    return 0;
}

static uint32_t mock_be(const unsigned char *p)
{ return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3]; }

static void mock_worker(int listener)
{
    int fd = accept(listener, NULL, NULL);
    if (fd < 0) _exit(30);
    unsigned char header[20], body[1024];
    int sets = 0;
    while (!mock_all(fd, header, sizeof(header), 0)) {
        uint32_t length = mock_be(header), type = mock_be(header+8);
        if (length < 16 || length-16 > sizeof(body) ||
            mock_all(fd, body, length-16, 0)) _exit(31);
        if (type != 12 && type != 14 && type != 5) _exit(32);
        if (type == 14) sets++;
        /* Only acknowledge fixture CREATE_DICUT / DICUT_SET / DESTROY. */
        header[0]=0; header[1]=0; header[2]=0; header[3]=20;
        header[8]=0; header[9]=0; header[10]=0; header[11]=105;
        unsigned char status[4] = {0};
        if (type == 14 && mock_reject_close) status[3] = 1;
        if (mock_all(fd, header, 20, 1) || mock_all(fd, status, 4, 1)) _exit(33);
    }
    close(fd);
    if (sets != mock_expect_sets) _exit(34);
    _exit(0);
}

static int mock_setup(void)
{
    strcpy(mock_directory, "/tmp/dicut-close-mock-XXXXXX");
    if (!mkdtemp(mock_directory)) return 20;
    snprintf(mock_socket, sizeof(mock_socket), "%s/worker.sock", mock_directory);
    int listener = socket(AF_UNIX, SOCK_STREAM, 0);
    struct sockaddr_un address = {.sun_family = AF_UNIX};
    strcpy(address.sun_path, mock_socket);
    if (listener < 0 || bind(listener, (void *)&address, sizeof(address)) ||
        chmod(mock_socket, 0600) || listen(listener, 1)) return 21;
    mock_pid = fork();
    if (mock_pid < 0) return 22;
    if (!mock_pid) mock_worker(listener);
    close(listener);
    setenv("PAUX_WORKER_SOCKET", mock_socket, 1);
    setenv("ATOK_DICUT_ALLOW_INITIAL_VIEW", "1", 1);
    /* Two distinct pipes satisfy the same public IPC descriptor contract. */
    int first[2], second[2];
    if (pipe(first) || pipe(second)) return 23;
    int read_fd = fcntl(first[0], F_DUPFD, 20);
    int write_fd = fcntl(second[1], F_DUPFD, 20);
    char value[32];
    snprintf(value, sizeof(value), "%d", write_fd);
    setenv("PAUX_PIPE_READ_PEER", value, 1);
    snprintf(value, sizeof(value), "%d", read_fd);
    setenv("PAUX_PIPE_WRITE_PEER", value, 1);
    int (*create_attr)(void **) = dlsym(RTLD_DEFAULT, "iiimcf_create_attr");
    int (*create_handle)(void *, void **) = dlsym(RTLD_DEFAULT, "iiimcf_create_handle");
    int (*create_context)(void *, void *, void **) = dlsym(RTLD_DEFAULT, "iiimcf_create_context");
    mock_create_set = dlsym(RTLD_DEFAULT, "iiimcf_create_aux_setvalues_event");
    mock_forward = dlsym(RTLD_DEFAULT, "iiimcf_forward_event");
    mock_ignore = dlsym(RTLD_DEFAULT, "iiimcf_ignore_event");
    void *attribute = NULL;
    if (!create_attr || !create_handle || !create_context || !mock_create_set ||
        !mock_forward || !mock_ignore || create_attr(&attribute) ||
        create_handle(attribute, &mock_handle) ||
        create_context(mock_handle, attribute, &mock_context)) return 24;
    return 0;
}

static int mock_close_notify(void)
{
    static const uint16_t name[] = {
        'j','p','.','c','o','.','j','u','s','t','s','y','s','t','e','m','.',
        'a','t','o','k','x','3','.','D','i','c','U','T','A','u','x',0};
    uint32_t values[] = {4, 0, 0xff000000, 0};
    if (mock_wrong_close) values[2] = 0xff000001;
    if (mock_wrong_token) values[3] = 1;
    const uint16_t text[] = {'X', 0};
    const uint16_t *strings[] = {text};
    if (mock_with_string) values[1] = 1;
    void *event = NULL;
    if (mock_create_set(name, 5, 4, values, mock_with_string,
                        mock_with_string ? strings : NULL, &event)) return 25;
    int result = mock_create_only ? 0 : mock_forward(mock_context, event);
    mock_ignore(event);
    if (mock_reject_close) return result ? 0 : 26;
    return result ? 26 : 0;
}

static int mock_finish(void)
{
    int (*destroy_handle)(void *) = dlsym(RTLD_DEFAULT, "iiimcf_destroy_handle");
    if (!destroy_handle || destroy_handle(mock_handle)) return 27;
    int status;
    if (waitpid(mock_pid, &status, 0) != mock_pid ||
        !WIFEXITED(status) || WEXITSTATUS(status)) return 28;
    unlink(mock_socket);
    rmdir(mock_directory);
    return 0;
}
