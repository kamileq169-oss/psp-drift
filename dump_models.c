#include "../src/model.h"
static void dump(FILE *f, Mesh *m, float ox, float oy, float oz, float rotY, float sx, int kind) {
    float s = sinf(rotY), c = cosf(rotY);
    for (int i = 0; i < m->n; i++) {
        float x = m->v[i].x * sx, y = m->v[i].y, z = m->v[i].z;
        float wx = ox + x * c + z * s, wz = oz - x * s + z * c;
        float rec[6] = { wx, y + oy, wz, 0, (float)kind, 0 }; memcpy(&rec[3], &m->v[i].c, 4);
        fwrite(rec, sizeof rec, 1, f);
    }
}
int main(int argc, char **argv) {
    model_init();
    static World W; world_build(&W);
    CarState cs; 
    int ci = argc > 1 ? atoi(argv[1]) : 0;
    carstate_default(&cs, ci);
    if (argc > 2) { cs.spoiler = 2; cs.stripes = 1; cs.rimStyle = atoi(argv[2]); cs.lip = 1; cs.color = 1; }
    model_build_car(ci, &cs);
    if (argc > 3) model_apply_damage_visual(40, 5);
    FILE *f = fopen("/tmp/car.bin", "wb");
    CarModel *m = &g_model;
    float cg = -m->cgZ;
    dump(f, &m->body, 0, 0, cg, 0, 1, 0);
    dump(f, &m->interior, 0, 0, cg, 0, 1, 0);
    dump(f, &m->lights, 0, 0, cg, 0, 1, 0);
    for (int a = 0; a < 2; a++) for (int sg = -1; sg <= 1; sg += 2) {
        Mesh *wm = &m->wheel[0];
        float wz = (a ? m->zAxR : m->zAxF) + cg;
        /* koło: lewe (x>0) lub prawe (lustro) - tu uproszczone przesunięcie po x */
        float s = sg;
        for (int i = 0; i < wm->n; i++) {
            float rec[6] = { s * (m->trackHalf + wm->v[i].x), wm->v[i].y + m->wheelR, wz + wm->v[i].z, 0, 0, 0 }; memcpy(&rec[3], &wm->v[i].c, 4);
            fwrite(rec, sizeof rec, 1, f);
        }
    }
    dump(f, &m->glass, 0, 0, cg, 0, 1, 1);
    fclose(f);
    model_build_world(&W);
    f = fopen("/tmp/world.bin", "wb");
    dump(f, &g_groundMesh, 0, 0, 0, 0, 1, 0);
    dump(f, &g_worldMesh, 0, 0, 0, 0, 1, 0);
    fclose(f);
    printf("body %d glass %d int %d wheel %d lights %d world %d verts\n", m->body.n, m->glass.n, m->interior.n, m->wheel[0].n, m->lights.n, g_worldMesh.n);
    return 0;
}
