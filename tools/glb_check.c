// Checks the GLB models written by tools/mesh_voxels.py (task 05.3): every file must load and
// validate with cgltf and have one triangle primitive with POSITION, NORMAL, COLOR_0 and the
// custom _PALINDEX attribute (unsigned bytes).
//
//   build/glb_check cache/models/*/*.glb
//
// Prints one line per problem and a summary; exit status 1 when any file fails.

#include <stdio.h>
#include <string.h>

#include "cgltf.h"

static int check(const char *path, unsigned long *triangles)
{
    cgltf_options options = {0};
    cgltf_data *data = NULL;
    cgltf_result r = cgltf_parse_file(&options, path, &data);
    if (r == cgltf_result_success)
        r = cgltf_load_buffers(&options, data, path);
    if (r == cgltf_result_success)
        r = cgltf_validate(data);
    if (r != cgltf_result_success) {
        printf("%s: cgltf error %d\n", path, (int)r);
        cgltf_free(data);
        return 0;
    }
    int ok = 1;
    if (data->meshes_count != 1 || data->meshes[0].primitives_count != 1) {
        printf("%s: expected one mesh with one primitive\n", path);
        ok = 0;
    } else {
        const cgltf_primitive *p = &data->meshes[0].primitives[0];
        int have[4] = {0};
        for (cgltf_size i = 0; i < p->attributes_count; i++) {
            const cgltf_attribute *a = &p->attributes[i];
            if (a->type == cgltf_attribute_type_position)
                have[0] = 1;
            else if (a->type == cgltf_attribute_type_normal)
                have[1] = 1;
            else if (a->type == cgltf_attribute_type_color)
                have[2] = 1;
            else if (a->name && strcmp(a->name, "_PALINDEX") == 0)
                have[3] = a->data->component_type == cgltf_component_type_r_8u && a->data->type == cgltf_type_scalar;
        }
        static const char *names[4] = {"POSITION", "NORMAL", "COLOR_0", "_PALINDEX (unsigned byte scalar)"};
        for (int i = 0; i < 4; i++) {
            if (!have[i]) {
                printf("%s: no %s\n", path, names[i]);
                ok = 0;
            }
        }
        if (p->type != cgltf_primitive_type_triangles || !p->indices) {
            printf("%s: not indexed triangles\n", path);
            ok = 0;
        } else {
            *triangles += p->indices->count / 3;
        }
    }
    cgltf_free(data);
    return ok;
}

int main(int argc, char **argv)
{
    int good = 0;
    unsigned long triangles = 0;
    for (int i = 1; i < argc; i++)
        good += check(argv[i], &triangles);
    printf("%d of %d files ok, %lu triangles\n", good, argc - 1, triangles);
    return good == argc - 1 ? 0 : 1;
}
