#if !defined( __tcoptions_H )
#define __tcoptions_H

   struct OPTIONS 
   {
		BOOL autosave;
		BOOL rememberAP;
		BOOL undec;
		BOOL res;
		BOOL debug;
		BYTE MaxDepth;
		BOOL sort;
		BOOL pdata;
		BOOL reloc;
		BOOL expandtree;	// expand the whole "Dll Dependency" tree
		char *p_ini;
		char tlexc[256];
   };

#endif
