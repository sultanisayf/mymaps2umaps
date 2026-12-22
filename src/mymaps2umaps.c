/*  This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with this program. If not, see <https://www.gnu.org/licenses/>. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define MAX_COLS 128
#define MAX_FIELD_LEN 16384

/* Reads one RFC 4180 CSV record (handling embedded newlines and escaped quotes).
 * Returns field count, 0 on EOF, or -1 on error. */
int read_csv_record(FILE *fp, char fields[MAX_COLS][MAX_FIELD_LEN]) {
    int col = 0, pos = 0;
    int in_quotes = 0;
    int c;

    fields[0][0] = '\0';

    while ((c = fgetc(fp)) != EOF) {
        if (in_quotes) {
            if (c == '"') {
                int next = fgetc(fp);
                if (next == '"') {
                    if (pos < MAX_FIELD_LEN - 1) fields[col][pos++] = '"';
                } else {
P                    in_quotes = 0;
                    if (next != EOF) ungetc(next, fp);
                }
            } else {
                if (pos < MAX_FIELD_LEN - 1) fields[col][pos++] = (char)c;
            }
        } else {
            if (c == '"') {
                in_quotes = 1;
            } else if (c == ',') {
                fields[col][pos] = '\0';
                col++;
                pos = 0;
                if (col >= MAX_COLS) return -1;
                fields[col][0] = '\0';
            } else if (c == '\r') {
                continue;
            } else if (c == '\n') {
                fields[col][pos] = '\0';
                return col + 1;
            } else {
                if (pos < MAX_FIELD_LEN - 1) fields[col][pos++] = (char)c;
            }
        }
    }

    if (col > 0 || pos > 0) {
        fields[col][pos] = '\0';
        return col + 1;
    }
    return 0;
}

/* Writes a field properly escaped for RFC 4180 CSV */
void write_csv_field(FILE *out, const char *str) {
    int needs_quotes = 0;
    for (const char *p = str; *p; p++) {
        if (*p == ',' || *p == '"' || *p == '\n' || *p == '\r') {
            needs_quotes = 1;
            break;
        }
    }

    if (!needs_quotes) {
        fputs(str, out);
        return;
    }

    fputc('"', out);
    for (const char *p = str; *p; p++) {
        if (*p == '"') fputc('"', out);
        fputc(*p, out);
    }
    fputc('"', out);
}

/* Extracts lon and lat from "POINT (lon lat)" or "POINT Z (lon lat alt)" */
int parse_wkt_point(const char *wkt, char *lon, char *lat, size_t buf_size) {
    const char *p = strstr(wkt, "POINT");
    if (!p) return 0;

    p = strchr(p, '(');
    if (!p) return 0;
    p++;

    while (isspace((unsigned char)*p)) p++;

    size_t i = 0;
    while (*p && !isspace((unsigned char)*p) && *p != ')' && i < buf_size - 1) {
        lon[i++] = *p++;
    }
    lon[i] = '\0';

    while (isspace((unsigned char)*p)) p++;

    i = 0;
    while (*p && !isspace((unsigned char)*p) && *p != ')' && i < buf_size - 1) {
        lat[i++] = *p++;
    }
    lat[i] = '\0';

    return (lon[0] != '\0' && lat[0] != '\0');
}

int main(int argc, char *argv[]) {
    FILE *in = stdin;
    if (argc > 1) {
        in = fopen(argv[1], "rb");
        if (!in) {
            perror("Error opening input file");
            return 1;
        }
    }

    char fields[MAX_COLS][MAX_FIELD_LEN];
    int num_cols = read_csv_record(in, fields);
    if (num_cols <= 0) {
        if (in != stdin) fclose(in);
        return 0;
    }

    /* Locate the WKT column (handle optional UTF-8 BOM on column 0) */
    int wkt_col = -1;
    for (int i = 0; i < num_cols; i++) {
        const char *hdr = fields[i];
        if (i == 0 && (unsigned char)hdr[0] == 0xEF &&
            (unsigned char)hdr[1] == 0xBB && (unsigned char)hdr[2] == 0xBF) {
            hdr += 3;
        }
        if (strcmp(hdr, "WKT") == 0) {
            wkt_col = i;
            break;
        }
    }

    if (wkt_col == -1) {
        fprintf(stderr, "Error: 'WKT' column not found in header.\n");
        if (in != stdin) fclose(in);
        return 1;
    }

    /* Output updated header */
    for (int i = 0; i < num_cols; i++) {
        if (i > 0) fputc(',', stdout);
        if (i == wkt_col) {
            fputs("lon,lat", stdout);
        } else {
            write_csv_field(stdout, fields[i]);
        }
    }
    fputc('\n', stdout);

    /* Process data rows */
    int row_num = 1;
    while ((num_cols = read_csv_record(in, fields)) > 0) {
        row_num++;
        if (wkt_col >= num_cols) continue;

        char lon[64], lat[64];
        if (!parse_wkt_point(fields[wkt_col], lon, lat, sizeof(lon))) {
            fprintf(stderr, "Warning: skipping row %d (unsupported or invalid WKT: %s)\n",
                    row_num, fields[wkt_col]);
            continue;
        }

        for (int i = 0; i < num_cols; i++) {
            if (i > 0) fputc(',', stdout);
            if (i == wkt_col) {
                fprintf(stdout, "%s,%s", lon, lat);
            } else {
                write_csv_field(stdout, fields[i]);
            }
        }
        fputc('\n', stdout);
    }

    if (in != stdin) fclose(in);
    return 0;
}
