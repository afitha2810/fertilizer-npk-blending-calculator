1  /*
  2   * Fertilizer NPK Blending Calculator
  3   * Course  : C Programming (U25RCSG01)
  4   * Compile : gcc npk_blend.c -o npk_blend -lm
  5   */
  6  #include <stdio.h>
  7  #include <stdlib.h>
  8  #include <string.h>
  9  #include <math.h>
 10  #include <ctype.h>
 11   
 12  #define DATA_FILE    "npk_recipes.dat"
 13  #define PRICE_FILE   "npk_prices.txt"
 14  #define REPORT_FILE  "npk_report.txt"
 15  #define NAME_LEN     40
 16  #define N_TOLERANCE  0.5       /* % N overshoot accepted when DAP alone gives enough N */
 17  #define EPS          1e-6
 18   
 19  enum { UREA, DAP, MOP, FILLER, NUM_MAT };                 /* material indices   */
 20  enum { MODE_GRADE = 1, MODE_RATIO = 2 };                  /* how target was given */
 21  enum { BLEND_OK, BLEND_N_EXCESS, BLEND_N_TOO_LOW, BLEND_OVERWEIGHT };
 22   
 23  /* One raw material: nutrient content (%), price and standard bag size */
 24  typedef struct {
 25      char   name[24];
 26      double nPct, pPct, kPct;     /* % N, % P2O5, % K2O            */
 27      double price;                /* Rs per kg                      */
 28      double bagKg;                /* standard bag size in kg        */
 29  } Material;
 30   
 31  typedef struct { double n, p, k; } Grade;                 /* N-P2O5-K2O in %    */
 32  typedef struct { double a, b, c, total; } RatioSpec;      /* N:P:K parts + total % */
 33   
 34  /* Union: the target is entered EITHER as a grade OR as a ratio, never both */
 35  typedef union {
 36      Grade     grade;
 37      RatioSpec ratio;
 38  } TargetSpec;
 39   
 40  typedef struct {
 41      int        id;
 42      char       name[NAME_LEN];
 43      int        mode;             /* MODE_GRADE or MODE_RATIO: tells which union member is valid */
 44      TargetSpec spec;
 45      Grade      target, actual;
 46      double     batchKg, productBagKg;
 47      double     kg[NUM_MAT];      /* kg of urea, DAP, MOP, filler   */
 48      double     cost;
 49      Material   mat[NUM_MAT];     /* snapshot of prices/bags used   */
 50  } Recipe;
 51   
 52  static const Material DEFAULTS[NUM_MAT] = {
 53      /* name            %N    %P2O5  %K2O  Rs/kg  bag kg */
 54      {"Urea",           46.0,   0.0,   0.0,  6.00, 45.0},
 55      {"DAP",            18.0,  46.0,   0.0, 27.00, 50.0},
 56      {"MOP (Potash)",    0.0,   0.0,  60.0, 34.00, 50.0},
 57      {"Filler (lime)",   0.0,   0.0,   0.0,  2.00, 50.0}
 58  };
 59   
 60  static Material current[NUM_MAT];        /* today's prices (loaded from file) */
 61   
 62  /* ---------------- 1. INPUT HELPERS ---------------- */
 63  static void flushLine(void)
 64  {
 65      int c;
 66      while ((c = getchar()) != '\n' && c != EOF);
 67  }
 68   
 69  int readInt(const char *msg, int lo, int hi)
 70  {
 71      int v, rc;
 72      while (1) {
 73          printf("%s", msg);
 74          rc = scanf("%d", &v);
 75          if (rc == EOF) exit(0);
 76          flushLine();
 77          if (rc == 1 && v >= lo && v <= hi) return v;
 78          printf("  Invalid! Enter a whole number from %d to %d.\n", lo, hi);
 79      }
 80  }
 81   
 82  double readDouble(const char *msg, double lo, double hi)
 83  {
 84      double v;
 85      int rc;
 86      while (1) {
 87          printf("%s", msg);
 88          rc = scanf("%lf", &v);
 89          if (rc == EOF) exit(0);
 90          flushLine();
 91          if (rc == 1 && v >= lo && v <= hi) return v;
 92          printf("  Invalid! Enter a number from %.15g to %.15g.\n", lo, hi);
 93      }
 94  }
 95   
 96  void readString(const char *msg, char *buf, int size)
 97  {
 98      size_t len;
 99      printf("%s", msg);
100      if (fgets(buf, size, stdin) == NULL) exit(0);
101      len = strlen(buf);
102      if (len > 0 && buf[len - 1] == '\n') buf[len - 1] = '\0';
103      else flushLine();                      /* discard extra characters */
104  }
105   
106  /* ---------------- 2. MATERIAL TABLE AND PRICES ---------------- */
107  void loadPrices(Material *m)
108  {
109      FILE *fp;
110      memcpy(m, DEFAULTS, sizeof DEFAULTS);
111      fp = fopen(PRICE_FILE, "r");
112      if (fp == NULL) return;                /* first run: keep defaults */
113      for (int i = 0; i < NUM_MAT; i++) {
114          double p, b;
115          if (fscanf(fp, "%lf %lf", &p, &b) != 2) break;
116          if (p > 0 && b > 0) { m[i].price = p; m[i].bagKg = b; }
117      }
118      fclose(fp);
119  }
120   
121  void savePrices(const Material *m)
122  {
123      FILE *fp = fopen(PRICE_FILE, "w");
124      if (fp == NULL) { perror("Cannot save prices"); return; }
125      for (int i = 0; i < NUM_MAT; i++)
126          fprintf(fp, "%.2f %.1f\n", m[i].price, m[i].bagKg);
127      fclose(fp);
128  }
129   
130  void printMaterials(const Material *m)
131  {
132      printf("\n%-3s %-15s %6s %6s %6s %9s %8s\n",
133             "No", "Material", "%N", "%P2O5", "%K2O", "Rs/kg", "Bag(kg)");
134      puts("---------------------------------------------------------------");
135      for (int i = 0; i < NUM_MAT; i++)
136          printf("%-3d %-15s %6.1f %6.1f %6.1f %9.2f %8.1f\n",
137                 i + 1, m[i].name, m[i].nPct, m[i].pPct, m[i].kPct,
138                 m[i].price, m[i].bagKg);
139  }
140   
141  void updatePrices(void)
142  {
143      int ch;
144      do {
145          printMaterials(current);
146          ch = readInt("\nMaterial number to edit (0 = done): ", 0, NUM_MAT);
147          if (ch > 0) {
148              Material *m = &current[ch - 1];          /* pointer to one table row */
149              m->price = readDouble("  New price (Rs per kg): ", 0.01, 100000.0);
150              m->bagKg = readDouble("  Standard bag size (kg): ", 1.0, 1000.0);
151          }
152      } while (ch != 0);
153      savePrices(current);
154      puts("Prices saved.");
155  }
156   
157  /* ---------------- 3. BLENDING CALCULATIONS ---------------- */
158  Grade ratioToGrade(const RatioSpec *r)
159  {
160      Grade g;
161      double sum = r->a + r->b + r->c;
162      g.n = r->total * r->a / sum;
163      g.p = r->total * r->b / sum;
164      g.k = r->total * r->c / sum;
165      return g;
166  }
167   
168  /* Grade of a mixture = sum(kg x % of nutrient) / batch weight */
169  void gradeOf(const Material *m, const double *kg, double batchKg, Grade *g)
170  {
171      g->n = g->p = g->k = 0.0;
172      for (int i = 0; i < NUM_MAT; i++) {
173          g->n += kg[i] * m[i].nPct;
174          g->p += kg[i] * m[i].pPct;
175          g->k += kg[i] * m[i].kPct;
176      }
177      g->n /= batchKg;
178      g->p /= batchKg;
179      g->k /= batchKg;
180  }
181   
182  /*
183   * Core calculation.  P2O5 comes only from DAP and K2O only from MOP, so those two
184   * are fixed first.  DAP also brings some N, and urea tops up the rest of the N.
185   * Whatever weight is left in the batch is filler.
186   * On BLEND_OVERWEIGHT, kg[FILLER] is negative: -kg[FILLER] is the shortfall in kg.
187   */
188  int calcBlend(const Material *m, const Grade *t, double batchKg,
189                double *kg, Grade *actual)
190  {
191      double nNeeded, nFromDap;
192      int status = BLEND_OK;
193   
194      for (int i = 0; i < NUM_MAT; i++) kg[i] = 0.0;
195      kg[DAP] = t->p * batchKg / m[DAP].pPct;
196      kg[MOP] = t->k * batchKg / m[MOP].kPct;
197   
198      nNeeded  = t->n * batchKg / 100.0;                 /* kg of N required   */
199      nFromDap = kg[DAP] * m[DAP].nPct / 100.0;          /* kg of N from DAP   */
200   
201      if (nNeeded >= nFromDap) {
202          kg[UREA] = (nNeeded - nFromDap) * 100.0 / m[UREA].nPct;
203      } else if ((nFromDap - nNeeded) * 100.0 / batchKg <= N_TOLERANCE) {
204          kg[UREA] = 0.0;                                /* DAP gives a little extra N */
205          status = BLEND_N_EXCESS;
206      } else {
207          return BLEND_N_TOO_LOW;                        /* impossible with these materials */
208      }
209   
210      kg[FILLER] = batchKg - (kg[UREA] + kg[DAP] + kg[MOP]);
211      if (kg[FILLER] < -EPS) return BLEND_OVERWEIGHT;    /* nutrients do not fit in the batch */
212      if (kg[FILLER] < 0.0) kg[FILLER] = 0.0;            /* remove rounding noise */
213   
214      gradeOf(m, kg, batchKg, actual);
215      return status;
216  }
217   
218  double blendCost(const Material *m, const double *kg)
219  {
220      double c = 0.0;
221      for (int i = 0; i < NUM_MAT; i++) c += kg[i] * m[i].price;
222      return c;
223  }
224   
225  double costPerNutrientKg(const Recipe *r)
226  {
227      double nutrientKg = r->batchKg * (r->actual.n + r->actual.p + r->actual.k) / 100.0;
228      return (nutrientKg > 0) ? r->cost / nutrientKg : 0.0;
229  }
230   
231  void explainFailure(const Material *m, const Grade *t, double batchKg,
232                      const double *kg, int status)
233  {
234      if (status == BLEND_N_TOO_LOW) {
235          double minN = t->p * m[DAP].nPct / m[DAP].pPct;
236          printf("\nNOT POSSIBLE with urea + DAP + potash.\n");
237          printf("DAP is the only phosphate source. The DAP needed for %.1f%% P2O5\n", t->p);
238          printf("already supplies %.2f%% N, more than the %.1f%% N asked for.\n", minN, t->n);
239          printf("Raise the N target to at least %.1f%% or lower the P2O5 target.\n",
240                 ceil((minN - N_TOLERANCE) * 10.0) / 10.0);
241      } else {
242          double need  = batchKg - kg[FILLER];            /* kg of nutrient materials */
243          double scale = batchKg / need;
244          printf("\nNOT POSSIBLE: the nutrient materials alone weigh %.1f kg,\n", need);
245          printf("but the batch is only %.1f kg, so no filler can be added.\n", batchKg);
246          printf("Reduce all three nutrient levels by about %.1f%%, e.g. try %.1f-%.1f-%.1f.\n",
247                 (1.0 - scale) * 100.0,
248                 floor(t->n * scale * 10.0) / 10.0,
249                 floor(t->p * scale * 10.0) / 10.0,
250                 floor(t->k * scale * 10.0) / 10.0);
251      }
252  }
253   
254  /* ---------------- 4. FILE HANDLING ---------------- */
255  int saveRecipe(const Recipe *r)
256  {
257      FILE *fp = fopen(DATA_FILE, "ab");
258      if (fp == NULL) { perror("Cannot open recipe file"); return 0; }
259      fwrite(r, sizeof(Recipe), 1, fp);
260      fclose(fp);
261      return 1;
262  }
263   
264  /* Reads the whole file into a malloc'd array; caller must free() it */
265  Recipe *loadAll(int *count)
266  {
267      FILE *fp;
268      Recipe *list;
269      long size;
270      int n;
271      *count = 0;
272      fp = fopen(DATA_FILE, "rb");
273      if (fp == NULL) return NULL;
274      fseek(fp, 0, SEEK_END);
275      size = ftell(fp);
276      rewind(fp);
277      n = (int)(size / (long)sizeof(Recipe));
278      if (n == 0) { fclose(fp); return NULL; }
279      list = malloc(n * sizeof(Recipe));
280      if (list == NULL) { fclose(fp); return NULL; }
281      *count = (int)fread(list, sizeof(Recipe), n, fp);
282      fclose(fp);
283      return list;
284  }
285   
286  int nextId(void)
287  {
288      int n, id;
289      Recipe *list = loadAll(&n);
290      id = (n > 0) ? list[n - 1].id + 1 : 1;
291      free(list);
292      return id;
293  }
294   
295  /* ---------------- 5. DISPLAY ---------------- */
296  void printBagPlan(const Recipe *r)
297  {
298      int full = (int)floor(r->batchKg / r->productBagKg + EPS);
299      double loose = r->batchKg - full * r->productBagKg;
300   
301      printf("\nBag planning\n");
302      printf("Finished blend : %.1f kg = ", r->batchKg);
303      if (loose <= 0.05)
304          printf("%d bag(s) of %.0f kg\n", full, r->productBagKg);
305      else if (full == 0)
306          printf("1 bag of %.1f kg\n", loose);
307      else
308          printf("%d full bag(s) of %.0f kg + 1 bag of %.1f kg\n", full, r->productBagKg, loose);
309   
310      printf("\n%-15s %10s %6s %9s %9s\n", "Raw material", "Need(kg)", "Bags", "Buy(kg)", "Left(kg)");
311      puts("---------------------------------------------------------");
312      for (int i = 0; i < NUM_MAT; i++) {
313          int bags;
314          double buy;
315          if (r->kg[i] < 0.005) continue;                 /* material not used */
316          bags = (int)ceil(r->kg[i] / r->mat[i].bagKg - EPS);
317          buy  = bags * r->mat[i].bagKg;
318          printf("%-15s %10.2f %6d %9.1f %9.2f\n",
319                 r->mat[i].name, r->kg[i], bags, buy, buy - r->kg[i]);
320      }
321  }
322   
323  void printRecipe(const Recipe *r)
324  {
325      double perKg = r->cost / r->batchKg;
326   
327      if (r->id > 0) printf("\n------------- Recipe #%d -------------\n", r->id);
328      else           printf("\n------------- Blend Result -------------\n");
329      printf("Name             : %s\n", r->name);
330      if (r->mode == MODE_GRADE)
331          printf("Target given as  : Grade %.1f-%.1f-%.1f\n",
332                 r->spec.grade.n, r->spec.grade.p, r->spec.grade.k);
333      else
334          printf("Target given as  : Ratio %.1f:%.1f:%.1f at %.1f%% total nutrient\n",
335                 r->spec.ratio.a, r->spec.ratio.b, r->spec.ratio.c, r->spec.ratio.total);
336      printf("Target grade     : N %.2f | P2O5 %.2f | K2O %.2f (%%)\n",
337             r->target.n, r->target.p, r->target.k);
338      printf("Achieved grade   : N %.2f | P2O5 %.2f | K2O %.2f (%%)\n",
339             r->actual.n, r->actual.p, r->actual.k);
340      printf("Batch size       : %.1f kg\n", r->batchKg);
341   
342      printf("\n%-15s %10s %9s %12s\n", "Material", "Qty (kg)", "Rs/kg", "Cost (Rs)");
343      puts("------------------------------------------------");
344      for (int i = 0; i < NUM_MAT; i++)
345          printf("%-15s %10.2f %9.2f %12.2f\n",
346                 r->mat[i].name, r->kg[i], r->mat[i].price, r->kg[i] * r->mat[i].price);
347      puts("------------------------------------------------");
348      printf("%-15s %10.2f %9s %12.2f\n", "TOTAL", r->batchKg, "", r->cost);
349   
350      printf("\nCost per kg of blend    : Rs %.2f\n", perKg);
351      printf("Cost per %.0f kg bag     : Rs %.2f\n", r->productBagKg, perKg * r->productBagKg);
352      printf("Cost per kg of nutrient : Rs %.2f\n", costPerNutrientKg(r));
353      printBagPlan(r);
354  }
355   
356  /* ---------------- 6. MAIN FEATURES ---------------- */
357  void offerSave(Recipe *r)
358  {
359      char ans[8];
360      readString("\nSave this recipe? (y/n): ", ans, sizeof ans);
361      if (tolower((unsigned char)ans[0]) == 'y') {
362          r->id = nextId();
363          if (saveRecipe(r)) printf("Recipe saved as #%d.\n", r->id);
364      } else {
365          puts("Not saved.");
366      }
367  }
368   
369  void newBlend(void)
370  {
371      Recipe r;
372      double sum;
373      int status;
374   
375      memset(&r, 0, sizeof r);
376      puts("\n===== NEW BLEND CALCULATION =====");
377      readString("Recipe name: ", r.name, NAME_LEN);
378      if (r.name[0] == '\0') strcpy(r.name, "Unnamed blend");
379   
380      puts("Give the target as:  1) Grade N-P2O5-K2O in %   2) Ratio + total nutrient %");
381      r.mode = readInt("Choose 1 or 2: ", MODE_GRADE, MODE_RATIO);
382   
383      if (r.mode == MODE_GRADE) {
384          puts("Hint: NPK 10-26-26 means 10% N, 26% P2O5 and 26% K2O in the final blend.");
385          do {
386              r.spec.grade.n = readDouble("  Target N    (%): ", 0.0, 100.0);
387              r.spec.grade.p = readDouble("  Target P2O5 (%): ", 0.0, 100.0);
388              r.spec.grade.k = readDouble("  Target K2O  (%): ", 0.0, 100.0);
389              sum = r.spec.grade.n + r.spec.grade.p + r.spec.grade.k;
390              if (sum <= 0 || sum > 100)
391                  puts("  N + P2O5 + K2O must be above 0 and at most 100. Try again.");
392          } while (sum <= 0 || sum > 100);
393          r.target = r.spec.grade;
394      } else {
395          puts("Hint: ratio 1:2:1 with 20% total nutrient gives grade 5-10-5.");
396          do {
397              r.spec.ratio.a = readDouble("  Ratio part N   : ", 0.0, 100.0);
398              r.spec.ratio.b = readDouble("  Ratio part P2O5: ", 0.0, 100.0);
399              r.spec.ratio.c = readDouble("  Ratio part K2O : ", 0.0, 100.0);
400              sum = r.spec.ratio.a + r.spec.ratio.b + r.spec.ratio.c;
401              if (sum <= 0) puts("  At least one ratio part must be above 0. Try again.");
402          } while (sum <= 0);
403          r.spec.ratio.total = readDouble("  Total nutrient N+P2O5+K2O in blend (%): ", 0.1, 100.0);
404          r.target = ratioToGrade(&r.spec.ratio);
405          printf("  Equivalent grade: %.2f-%.2f-%.2f\n", r.target.n, r.target.p, r.target.k);
406      }
407   
408      r.batchKg      = readDouble("Batch size to prepare (kg): ", 1.0, 1000000.0);
409      r.productBagKg = readDouble("Bag size for the finished blend (kg): ", 1.0, 1000.0);
410   
411      memcpy(r.mat, current, sizeof r.mat);               /* freeze today's prices */
412      status = calcBlend(r.mat, &r.target, r.batchKg, r.kg, &r.actual);
413      if (status == BLEND_N_TOO_LOW || status == BLEND_OVERWEIGHT) {
414          explainFailure(r.mat, &r.target, r.batchKg, r.kg, status);
415          return;
416      }
417      r.cost = blendCost(r.mat, r.kg);
418      printRecipe(&r);
419      if (status == BLEND_N_EXCESS)
420          printf("\nNote: DAP alone gives slightly more N than asked (+%.2f%%), so no urea is needed.\n",
421                 r.actual.n - r.target.n);
422      offerSave(&r);
423  }
424   
425  void viewAll(void)
426  {
427      int n;
428      Recipe *list = loadAll(&n);
429      if (list == NULL) { puts("\nNo recipes found."); return; }
430   
431      printf("\n%-4s %-20s %-18s %9s %9s %10s\n",
432             "ID", "Name", "Target grade", "Batch(kg)", "Rs/kg", "Cost(Rs)");
433      puts("-----------------------------------------------------------------------");
434      for (int i = 0; i < n; i++) {
435          const Recipe *r = &list[i];
436          char g[40];
437          sprintf(g, "%.1f-%.1f-%.1f", r->target.n, r->target.p, r->target.k);
438          printf("%-4d %-20.20s %-18s %9.1f %9.2f %10.2f\n",
439                 r->id, r->name, g, r->batchKg, r->cost / r->batchKg, r->cost);
440      }
441      printf("\nTotal recipes: %d\n", n);
442      free(list);
443  }
444   
445  /* Recursive binary search - recipes are stored in increasing ID order */
446  int findById(const Recipe *l, int low, int high, int id)
447  {
448      int mid;
449      if (low > high) return -1;
450      mid = low + (high - low) / 2;
451      if (l[mid].id == id) return mid;
452      if (id < l[mid].id) return findById(l, low, mid - 1, id);
453      return findById(l, mid + 1, high, id);
454  }
455   
456  void searchById(void)
457  {
458      int n, id, idx;
459      Recipe *list = loadAll(&n);
460      if (list == NULL) { puts("\nNo recipes found."); return; }
461      id  = readInt("Enter recipe ID: ", 1, 100000);
462      idx = findById(list, 0, n - 1, id);
463      if (idx < 0) puts("Recipe not found.");
464      else         printRecipe(&list[idx]);
465      free(list);
466  }
467   
468  /* Case-insensitive substring search using pointer arithmetic */
469  int containsIgnoreCase(const char *hay, const char *needle)
470  {
471      size_t nl = strlen(needle);
472      if (nl == 0) return 1;
473      for (; *hay; hay++) {
474          size_t i = 0;
475          while (i < nl && hay[i] &&
476                 tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i]))
477              i++;
478          if (i == nl) return 1;
479      }
480      return 0;
481  }
482   
483  void searchByName(void)
484  {
485      int n, found = 0;
486      char key[NAME_LEN];
487      Recipe *list = loadAll(&n);
488      if (list == NULL) { puts("\nNo recipes found."); return; }
489      readString("Enter part of the recipe name: ", key, NAME_LEN);
490      for (int i = 0; i < n; i++)
491          if (containsIgnoreCase(list[i].name, key)) {
492              printRecipe(&list[i]);
493              found++;
494          }
495      if (!found) puts("No matching recipe found.");
496      free(list);
497  }
498   
499  /* Re-run a saved target for a different batch size using today's prices */
500  void scaleRecipe(void)
501  {
502      int n, id, idx, status;
503      Recipe r;
504      char oldName[NAME_LEN];
505      Recipe *list = loadAll(&n);
506      if (list == NULL) { puts("\nNo recipes found."); return; }
507   
508      id  = readInt("Enter recipe ID to scale: ", 1, 100000);
509      idx = findById(list, 0, n - 1, id);
510      if (idx < 0) { puts("Recipe not found."); free(list); return; }
511      r = list[idx];                                      /* structure copy */
512      free(list);
513   
514      r.batchKg = readDouble("New batch size (kg): ", 1.0, 1000000.0);
515      strcpy(oldName, r.name);
516      snprintf(r.name, NAME_LEN, "%.24s x%.0fkg", oldName, r.batchKg);
517      memcpy(r.mat, current, sizeof r.mat);               /* use today's prices */
518      status = calcBlend(r.mat, &r.target, r.batchKg, r.kg, &r.actual);
519      if (status == BLEND_N_TOO_LOW || status == BLEND_OVERWEIGHT) {
520          explainFailure(r.mat, &r.target, r.batchKg, r.kg, status);
521          return;
522      }
523      r.cost = blendCost(r.mat, r.kg);
524      r.id = 0;                                           /* not saved yet */
525      printRecipe(&r);
526      offerSave(&r);
527  }
528   
529  static int cmpNutrientCost(const void *x, const void *y)   /* used by qsort */
530  {
531      double a = costPerNutrientKg((const Recipe *)x);
532      double b = costPerNutrientKg((const Recipe *)y);
533      return (a > b) - (a < b);
534  }
535   
536  void statistics(void)
537  {
538      int n;
539      double sum = 0.0;
540      Recipe *list = loadAll(&n);
541      if (list == NULL) { puts("\nNo recipes found."); return; }
542   
543      for (int i = 0; i < n; i++) sum += list[i].cost / list[i].batchKg;
544      printf("\n========== SUMMARY ==========\n");
545      printf("Saved recipes        : %d\n", n);
546      printf("Average cost per kg  : Rs %.2f\n", sum / n);
547   
548      qsort(list, n, sizeof(Recipe), cmpNutrientCost);    /* cheapest nutrient first */
549      printf("\nRanking by cost per kg of nutrient (fair across different grades)\n");
550      printf("%-5s %-4s %-20s %-18s %9s\n", "Rank", "ID", "Name", "Achieved grade", "Rs/kg nut");
551      puts("-----------------------------------------------------------------");
552      for (int i = 0; i < n; i++) {
553          char g[40];
554          sprintf(g, "%.1f-%.1f-%.1f", list[i].actual.n, list[i].actual.p, list[i].actual.k);
555          printf("%-5d %-4d %-20.20s %-18s %9.2f\n",
556                 i + 1, list[i].id, list[i].name, g, costPerNutrientKg(&list[i]));
557      }
558      printf("\nCheapest nutrient : #%d %s\n", list[0].id, list[0].name);
559      printf("Costliest nutrient: #%d %s\n", list[n - 1].id, list[n - 1].name);
560      free(list);
561  }
562   
563  void deleteRecipe(void)
564  {
565      int n, id, idx;
566      char ans[8];
567      FILE *fp;
568      Recipe *list = loadAll(&n);
569      if (list == NULL) { puts("\nNo recipes found."); return; }
570   
571      id  = readInt("Enter recipe ID to delete: ", 1, 100000);
572      idx = findById(list, 0, n - 1, id);
573      if (idx < 0) { puts("Recipe not found."); free(list); return; }
574   
575      printRecipe(&list[idx]);
576      readString("Delete this recipe? (y/n): ", ans, sizeof ans);
577      if (tolower((unsigned char)ans[0]) == 'y') {
578          fp = fopen(DATA_FILE, "wb");
579          if (fp == NULL) { perror("File error"); free(list); return; }
580          for (int i = 0; i < n; i++)
581              if (i != idx) fwrite(&list[i], sizeof(Recipe), 1, fp);
582          fclose(fp);
583          puts("Recipe deleted.");
584      } else {
585          puts("Cancelled.");
586      }
587      free(list);
588  }
589   
590  void exportReport(void)
591  {
592      int n;
593      FILE *fp;
594      Recipe *list = loadAll(&n);
595      if (list == NULL) { puts("\nNo recipes to export."); return; }
596      fp = fopen(REPORT_FILE, "w");
597      if (fp == NULL) { perror("Cannot create report"); free(list); return; }
598   
599      fprintf(fp, "NPK BLENDING REPORT\n===================\n\n");
600      for (int i = 0; i < n; i++) {
601          const Recipe *r = &list[i];
602          fprintf(fp, "#%d | %s | Target %.1f-%.1f-%.1f | Batch %.1f kg | "
603                      "Urea %.1f | DAP %.1f | MOP %.1f | Filler %.1f | Cost Rs %.2f (Rs %.2f/kg)\n",
604                  r->id, r->name, r->target.n, r->target.p, r->target.k, r->batchKg,
605                  r->kg[UREA], r->kg[DAP], r->kg[MOP], r->kg[FILLER],
606                  r->cost, r->cost / r->batchKg);
607      }
608      fclose(fp);
609      free(list);
610      printf("Report written to %s\n", REPORT_FILE);
611  }
612   
613  /* ---------------- 7. MAIN MENU ---------------- */
614  int main(void)
615  {
616      int choice;
617      loadPrices(current);
618      do {
619          printf("\n=========================================\n");
620          printf("   FERTILIZER NPK BLENDING CALCULATOR\n");
621          printf("=========================================\n");
622          printf(" 1. New Blend Calculation\n");
623          printf(" 2. View / Update Fertilizer Prices\n");
624          printf(" 3. View All Saved Recipes\n");
625          printf(" 4. Search Recipe by ID\n");
626          printf(" 5. Search Recipe by Name\n");
627          printf(" 6. Scale a Recipe to a New Batch Size\n");
628          printf(" 7. Cost Ranking and Summary\n");
629          printf(" 8. Delete a Recipe\n");
630          printf(" 9. Export Report to Text File\n");
631          printf(" 0. Exit\n");
632          choice = readInt("Enter your choice: ", 0, 9);
633   
634          switch (choice) {
635          case 1: newBlend();      break;
636          case 2: updatePrices();  break;
637          case 3: viewAll();       break;
638          case 4: searchById();    break;
639          case 5: searchByName();  break;
640          case 6: scaleRecipe();   break;
641          case 7: statistics();    break;
642          case 8: deleteRecipe();  break;
643          case 9: exportReport();  break;
644          case 0: puts("Goodbye! Recipes saved in " DATA_FILE); break;
645          }
646      } while (choice != 0);
647      return 0;
648  }

