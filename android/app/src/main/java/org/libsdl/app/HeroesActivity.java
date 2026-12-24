package org.libsdl.app;

public class HeroesActivity extends SDLActivity {
    @Override
    protected String getMainFunction() {
        return "aurora_main";
    }

    @Override
    protected String[] getArguments() {
        String dir = getSharedPreferences("heroes_prefs", MODE_PRIVATE).getString("data_dir", "");
        return dir.isEmpty() ? new String[0] : new String[]{ dir };
    }
}
