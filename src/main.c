#ifdef _WIN32
#define _CRT_SECURE_NO_DEPRECATE
#endif

// Needed for stdio, it makes dprintf defined.
#define _POSIX_C_SOURCE 200809L

// linux only
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODE_UNSET 0u
#define MODE_PRINT 1u << 0
#define MODE_MACRO 1u << 1

void process_bytes(char* bytes, size_t bytes_count, FILE* out_file) {
    if (bytes == NULL || bytes_count == 0 || out_file == NULL) return;

    char* section_start    = bytes;
    int   section_len      = 0;
    int   code             = 0;
    unsigned int code_mode = MODE_UNSET;

    char fmt_str[16];
    int fmt_str_len = 0;

    size_t bytes_offset = 0;
    for( ;bytes_offset < bytes_count; ) {
        section_start  = bytes + bytes_offset;
        section_len    = 0;
        code_mode     &= ~MODE_PRINT;
        fmt_str_len    = 0;

        if (!code) {
            // todo read until <# or end of file
            for (;;) {
                if (bytes_offset == bytes_count) break;

                // If we reached a code block tag ('<#'), we're updating the code bool and stop reading
                // Else we just continue to read, and increment the section length and the number of bytes read.
                if (bytes_offset + 1 < bytes_count && section_start[section_len] == '<' && section_start[section_len + 1] == '#') {
                    code          = 1;
                    break;
                } else {
                    section_len  += 1;
                    bytes_offset += 1;
                }
            }

            // If the text section is empty, for example, the file start with '<#' or we are between block tags '#><#'
            // we just continue the most outer loop.
            if (section_len == 0) {
                continue;
            }

            // We have te text section boundaries, so we're writing the corresponding C code.
            fprintf(out_file, "write(fd, \"");
            // Because text file can have special characters like '\n', it could mess up the file C code
            // so we're formtting them to HEX, and specifying that those are HEX values for the final C code.
            // This avoid a lot of manual escaping.
            for (int i = 0; i < section_len; i += 1) {
                fprintf(out_file, "\\x%02x", section_start[i]);
            }
            fprintf(out_file, "\", %d);%s\n", section_len, code_mode & MODE_MACRO ? " \\" : "");
        } else {
            
            // We check backward to see if the code section is the opening of the line (ignoring leading whitespace)
            // this is used to skip line break at the end of the code block if there is one. This way the resulting template doesn't
            // get empty line written to due to a line which previously contained only code.
            int line_break_before = 0;
            for (size_t i = 1; i < bytes_offset; i += 1) {
                if (*(section_start - i) != ' ' && *(section_start - i) != '\n') break;

                if (*(section_start - i) == '\n') {
                    line_break_before = 1;
                    break;
                }
            }

            // When we reach a code block '<#', the tag is always included, so we skip this tag
            section_start += 2;
            bytes_offset  += 2;

            // TODO: test when file finisg with <#def or any other invalid state in middle of next check.
            if (*section_start == '=') {
                // When a '=' is attached to a beginning code tag ('<#='), it means that we want to display a variable value,
                // We set the code mode to MODE_PRINT so we can handle it in a specific manner later.
                // The tag '<#=' is just a printf (more precisely: dprintf).
                
                // Skip the '=' character and set the MODE_PRINT.
                section_start += 1;
                bytes_offset  += 1;
                code_mode     |= MODE_PRINT;

                // A format string can be written just after the '=' character ('<#=d'), so this section
                // read and keep the format string aside. 
                // Like said before the '<#=' result in a printf in C, so you can use printf specific placeholders
                // to print the value the way you want (example to print number: '<#=d').
                // Note: that for the moment the size of the format is limitted to 16 and you should
                // not have space. Later surrounding a format string with " could help define more longer formatting.
                int fmt_str_too_long = 0;
                for(;bytes_offset < bytes_count && *section_start != ' ' && *section_start != '\r' && *section_start != '\n';) {
                    if (fmt_str_len < 16) {
                        fmt_str[fmt_str_len] = *section_start;
                        fmt_str_len += 1;
                    } else if (!fmt_str_too_long) {
                        fmt_str_too_long = 1;
                    }

                    // we take care of skipping the format string of the section start and 
                    // incrementing the total bytes read
                    section_start  += 1;
                    bytes_offset   += 1;
                }

                // By default, if no format string specified, 's' is used to display as string.
                if (fmt_str_len == 0) {
                    fmt_str[0]  = 's';
                    fmt_str_len = 1;
                }

                if (fmt_str_too_long) {
                    printf("format string too long, reduced to '%.*s'\n", fmt_str_len, fmt_str);
                }
            } else if(bytes_offset + strlen("define") < bytes_count && strncmp(section_start, "define", strlen("define")) == 0) {
                // Macro can be used to defined reusable components, we define macro with code tag followed by 'define' like un C
                // ('<#define ...')
                // This activated the MODE_MACRO on the code_mode because we want to handle multiline in macro
                // so we have to add an extra '\' chararacter at the end of each line of the macro.
                
                // To avoid two macro to be joined (if one is defined before) and considered like a a macro inside a macro.
                fprintf(out_file, "\n");

                // Here we don't skip the define, we backwarding the section start so that it points to #,
                // this way when written in the generated file it will write '#define' which is the 
                // macro definition in C.
                section_start -= 1;
                code_mode     |= MODE_MACRO;
            } else if(bytes_offset + strlen("end") < bytes_count && strncmp(section_start, "end", strlen("end")) == 0) {
                // When we reach a '<#end' tag it means that the macro definition is finished, so we remove
                // the MODE_MACRO and skipping the 'end' characters.
                section_start += strlen("end");
                bytes_offset  += strlen("end");
                code_mode     &= ~MODE_MACRO;
            }

            // Skipping whitespaces before the C code.
            for(;bytes_offset < bytes_count && (*section_start == ' ' || *section_start == '\r' || *section_start == '\n');) {
                section_start += 1;
                bytes_offset  += 1;
            }

            // This read until #> or end of file is reached.
            for(;;) {
                if (section_start[section_len] == '#' && section_start[section_len + 1] == '>') {
                    // We reach the end of the code block. We skip '#>' here.
                    bytes_offset += 2;

                    // If a line in the file contains only code, the code block will be surrounded by line break
                    // like this example: \n<# for (...) { #>\n, but once the final file is written because line break
                    // are outside of the code blocks, they both will be written like so : \n\n and 
                    // this will make an empty line in the final file, so in this case we skip the line break which is
                    // just after de closing tag #>.
                    if (line_break_before) {
                        while (bytes[bytes_offset] == ' ' || bytes[bytes_offset] == '\r' || bytes[bytes_offset] == '\n') {
                            bytes_offset += 1;
                        }
                    }

                    // We reached the end of code block, so we are setting the code bool to false.
                    code          = 0;
                    break;
                } else {
                    section_len  += 1;
                    bytes_offset += 1;
                }
            }

            // Once the section_len is known we trim the trailing white space for the code which will be written
            for(;section_len > 0 && (section_start[section_len - 1] == ' ' || section_start[section_len - 1] == '\r' || section_start[section_len - 1] == '\n');) {
                section_len -= 1;
            }

            // If no code to write we continue the outer most loop.
            if (section_len == 0) {
                continue;
            }
            
            if (code_mode & MODE_PRINT) {
                // When in MODE_PRINT we write a printf to an fd with the variable to display and the format they specified.
                // Note: If concatenation is needed or '.*s' is used, because we print all the string defined
                // inside the tags : <#= the_section #>, multiple values can be given separated by commas
                // example: <#=.*s 4, "only_the_four_char" #> will result in dprintf(fd, "%.*s", 4, "four_chars") and 
                // only 'four' will be printed.
                fprintf(out_file, "dprintf(fd, \"%c%.*s\", %.*s);%s\n", '%', fmt_str_len, fmt_str, section_len, section_start, code_mode & MODE_MACRO ? " \\" : "");
            } else if(code_mode & MODE_MACRO) {
                // for code blocks on multiple lines, if inside macro, '\' should be added at the end of each line.
                // so here, we print the section line by line to add '\' at the end instead of everything in one go.
                int sub_section_len = 0;
                for (int i = 0; i <= section_len; i += 1) {
                    if (section_start[sub_section_len] == '\n' || i == section_len) {

                        // Check if the line ends with in CRLF two know by huw much we should move the section
                        // start forward later.
                        int is_crlf = 0;
                        if (sub_section_len > 0 && section_start[sub_section_len - 1] == '\r' && section_start[sub_section_len] == '\n') {
                            is_crlf          = 1;
                            sub_section_len -= 1;
                        }

                        fprintf(out_file, "%.*s \\\n", sub_section_len, section_start);

                        if (i < section_len) {
                            section_start   = section_start + sub_section_len + (is_crlf ? 2 : 1);
                        }

                        sub_section_len = 0;
                    } else {
                        sub_section_len += 1;
                    }
                }
            } else {
                // Here we simply print the full code section in one go.
                fprintf(out_file, "%.*s\n", section_len, section_start);
            }
        }
    }

    // Every single bytes of the file should have been read and processed in the main loop.
    // If we arrive here with less bytes read than the total bytes count, a possible error occurred
    // and the file has not been processed completely, we should return an error.
    if (bytes_offset < bytes_count) {
        if (!code) {
            printf("invalid state text block not terminated");
        } else {
            printf("invalid state code block not terminated");
        }
        // TODO: return error
    }
}

int read_entire_file(const char* file_path, char** file_bytes, size_t* file_size) {
    FILE* file = fopen(file_path, "rb");
    if (file == NULL) {
        perror("error while trying to open template file");
        return 0;
    }

    fseek(file, 0, SEEK_END);
    *file_size = ftell(file);
    rewind(file);

    *file_bytes = (char*) malloc(sizeof(char) * ((*file_size) + 1));
    if (file_bytes == NULL) {
        perror("error while trying to allocate file bytes buffer");
        fclose(file);
        return 0;
    }

    size_t bytes_read = fread(*file_bytes, sizeof(char), *file_size, file);
    if (bytes_read != *file_size) {
        printf("Not all file bytes has been read. file_size=%zu bytes_read=%zu", *file_size, bytes_read);
        fclose(file);
        free(file_bytes);
        return 0;
    }

    (*file_bytes)[*file_size] = '\0';

    fclose(file);
    return 1;
}

int main(void) {
    // TODO: cli tools call logic.
    // -f process a file ?
    // -d process a dir ?

    // size_t file_size;
    // char*  file_bytes;
    // FILE* out_file;
    //
    // if (!read_entire_file("views/index.html", &file_bytes, &file_size)) return -1;
    // out_file = fopen("output/html_index.h", "wb");
    // process_bytes(file_bytes, file_size, out_file);
    // free(file_bytes);
    // fclose(out_file);
    return 0;
}


